# SPDX-License-Identifier: MIT
#
# What a Perl script sees: https://hexchat.readthedocs.io/en/latest/script_perl.html
# The functions that begin with an underscore and aren't here are perl.c's.
package HexChat;

# First of all, so that a script sees none of the names below: @_ is all there is.
sub _compile { utf8::encode($_[1]) if utf8::is_utf8($_[1]); return eval "package $_[0];\n#line 1 \"$_[1]\"\n$_[2]" }

use strict;
use warnings;
no warnings 'redefine';

# before anything of a script's is compiled: it may end itself, not us
BEGIN { *CORE::GLOBAL::exit = sub (;$) { die "a script can't exit()\n" } }

use Exporter ();
our (@ISA, @EXPORT, @EXPORT_OK, %EXPORT_TAGS);

use constant {
    PRI_HIGHEST => 127, PRI_HIGH => 64, PRI_NORM => 0, PRI_LOW => -64, PRI_LOWEST => -128,
    EAT_NONE => 0, EAT_HEXCHAT => 1, EAT_XCHAT => 1, EAT_PLUGIN => 2, EAT_ALL => 3,
    FD_READ => 1, FD_WRITE => 2, FD_EXCEPTION => 4, FD_NOTSOCKET => 8,
    KEEP => 1, REMOVE => 0,
};

BEGIN {
    @ISA = 'Exporter';
    my @constants = qw(PRI_HIGHEST PRI_HIGH PRI_NORM PRI_LOW PRI_LOWEST EAT_NONE EAT_HEXCHAT EAT_XCHAT EAT_PLUGIN EAT_ALL
                       FD_READ FD_WRITE FD_EXCEPTION FD_NOTSOCKET KEEP REMOVE);
    my @hooks = qw(hook_server hook_command hook_print hook_timer hook_fd unhook);
    my @util  = qw(register nickcmp strip_code send_modes print prnt printf prntf command commandf emit_print find_context get_context set_context
                   get_info get_prefs get_list context_info user_info plugin_pref_set plugin_pref_get plugin_pref_delete plugin_pref_list);
    @EXPORT = @constants;
    @EXPORT_OK = (@constants, @hooks, @util);
    %EXPORT_TAGS = (all => [@EXPORT_OK], constants => \@constants, hooks => \@hooks, util => \@util);
    # one package under its three names
    no strict 'refs';
    *{'Xchat::'} = *{'Nexchat::'} = *{'HexChat::'};
    $INC{$_} = 'built in' for qw(HexChat.pm Xchat.pm Nexchat.pm);
}

our %scripts;     # file => {file, package, name, hooks => {handle => {data}}, shutdown, listed, running, gone}
our %packages;    # theirs, also of one that's unloaded and still running
our $current;     # the script that runs

# ── hooks ─────────────────────────────────────────────────────────────

# A sub, or the name of one in the package that calls us.
sub _sub {
    my ($what) = @_;
    return $what if ref $what;
    return sub { } unless defined $what;
    $what =~ s/^&//;
    my ($at, $package) = (1);
    ($package) = caller $at++ while !defined $package || $package eq 'HexChat';
    $what = "${package}::$what" if $what !~ /::|'/;
    no strict 'refs';
    return \&{$what};
}

sub _keep {
    my ($script, $handle, $data) = @_;
    $script->{hooks}{$handle} = { data => $data } if $script;
    return $handle;
}

# Something of a script's, as itself. It may unload itself in there.
sub _call {
    my ($script, $call, @args) = @_;
    local $current = $script;
    ++$script->{running} if $script;
    my $got = eval { $call->(@args) };
    my $why = $@;
    HexChat::print($why) if $why;
    _forget($script) if $script && !--$script->{running} && $script->{gone};
    return $got;
}

sub _hook_words {
    my ($kind, $name, $callback, $o) = @_;
    return undef unless defined $name && @_ >= 3;
    $o = {} unless ref $o eq 'HASH';
    my ($call, $data, $script) = (_sub($callback), $o->{data}, $current);
    my $run = sub {
        my $eat = _call($script, $call, @_, $data);
        return defined $eat && $eat =~ /^\d+$/ ? $eat : 0;
    };
    return _keep($script, _hook($kind, $name, $o->{priority} // PRI_NORM, $run, $o->{help_text}), $data);
}
sub hook_server  { return _hook_words('s', @_) }
sub hook_command { return _hook_words('c', @_) }
sub hook_print   { return _hook_words('p', @_) }

sub hook_timer {
    my ($ms, $callback, $o) = @_;
    return undef unless defined $ms && @_ >= 2;
    my $data = ref $o eq 'HASH' && exists $o->{data} ? $o->{data} : $o;
    my ($call, $script, $where) = (_sub($callback), $current, get_context());
    my $handle;
    my $run = sub {
        _set_context($where) if defined $where;
        return 1 if _call($script, $call, $data);
        delete $script->{hooks}{$handle} if $script;
        return 0;
    };
    return $handle = _keep($script, _hook('t', $ms, 0, $run, undef), $data);
}

sub hook_fd {
    my ($fh, $callback, $o) = @_;
    my $fd = fileno $fh;
    return undef unless defined $fd && @_ >= 2;
    $o = {} unless ref $o eq 'HASH';
    my ($call, $data, $script) = (_sub($callback), $o->{data}, $current);
    my $handle;
    my $run = sub {
        return 1 if _call($script, $call, $fh, $_[0], $data);
        delete $script->{hooks}{$handle} if $script;
        return 0;
    };
    return $handle = _keep($script, _hook('f', $fd, $o->{flags} // FD_READ, $run, undef), $data);
}

sub unhook {
    my ($handle) = @_;
    return unless defined $handle && $handle =~ /^\d+$/ && _unhook($handle);
    for my $s ($current // (), values %scripts) {
        my $hook = delete $s->{hooks}{$handle} or next;
        return $hook->{data};
    }
    return;
}

# ── doing ─────────────────────────────────────────────────────────────

# $do in each of the places asked for, and back. How many there were.
sub _in {
    my ($do, $channels, $servers) = @_;
    if (!defined $channels && !defined $servers) {
        $do->();
        return 1;
    }
    my ($here, $count) = (get_context(), 0);
    for my $server (ref $servers eq 'ARRAY' ? @$servers : $servers) {
        for my $channel (ref $channels eq 'ARRAY' ? @$channels : $channels) {
            next unless set_context($channel, $server);
            $do->();
            ++$count;
        }
    }
    _set_context($here) if defined $here;
    return $count;
}

sub print {
    my ($text, @where) = @_;
    return '' unless defined $text;
    $text = join '', map { $_ // '' } @$text if ref $text eq 'ARRAY';
    $text =~ s/\n\z// if $text =~ /\n./s || $text =~ /[^\n]\n\z/;
    return _in(sub { _print($text) }, @where);
}
sub printf   { my $format = shift; return HexChat::print(sprintf $format, @_) }
sub prnt     { goto &HexChat::print }
sub prntf    { goto &HexChat::printf }

sub command {
    my ($commands, @where) = @_;
    return '' unless defined $commands;
    my @all = ref $commands eq 'ARRAY' ? @$commands : $commands;
    return _in(sub { _command($_) for @all }, @where);
}
sub commandf { my $format = shift; return command(sprintf $format, @_) }

sub emit_print {
    my ($event, @args) = @_;
    return defined $event ? _emit($event, @args) : 0;
}

sub send_modes {
    my ($targets, $sign, $mode, $per_line) = @_;
    $targets = [$targets] unless ref $targets eq 'ARRAY';
    return unless defined $sign && $sign =~ /^[+-]$/ && defined $mode && length $mode == 1;
    _send_modes($targets, $sign, $mode, $per_line // 0);
    return 1;
}

# ── asking ────────────────────────────────────────────────────────────

sub find_context { return _find_context(@_[0, 1]) }

sub set_context {
    my ($what, $server) = @_;
    # a context is a number, and no channel is
    my $context = defined $what && !defined $server && $what =~ /^\d+$/ ? $what : find_context($what, $server);
    return defined $context ? _set_context($context) : 0;
}

sub get_info {
    my ($id) = @_;
    return undef unless defined $id;
    return get_prefs($id) if $id eq 'state_cursor' || $id eq 'id';
    return _get_info($id);
}

sub strip_code {
    my $plain = _strip($_[0]);
    return $plain if defined wantarray;
    $_[0] = $plain;
    return;
}

sub get_list {
    my ($name) = @_;
    return _networks() if defined $name && $name eq 'networks';
    my $rows = defined $name ? _list($name) : undef;
    if (!$rows) {
        require Carp;
        Carp::carp("'" . ($name // '') . "' isn't a list");
        return;
    }
    return @$rows;
}

sub context_info {
    my ($context) = @_;
    my $here = get_context();
    $context //= $here;
    return undef unless defined $context && _set_context($context);
    my ($info) = grep { $_->{context} == $context } get_list('channels');
    if ($info) {
        $info->{$_} = get_info($_)
            for qw(away channel charset host inputbox libdirfs modes network nick nickserv server topic version win_ptr win_status configdir xchatdir xchatdirfs state_cursor);
    }
    _set_context($here) if defined $here;
    return $info;
}

sub user_info {
    my $nick = shift // get_info('nick');
    return undef unless defined $nick;
    my ($user) = grep { nickcmp($_->{nick}, $nick) == 0 } get_list('users');
    return $user;
}

sub plugin_pref_list { return { map { $_ => plugin_pref_get($_) } grep { length } split /,/, _pref_names() } }

# The Network List, from its file: the plugin interface doesn't have it.
sub _networks {
    open my $in, '<:encoding(UTF-8)', get_info('configdir') . '/servlist.conf' or return;
    my (@all, $n);
    my %text = (I => 'irc_nick1', i => 'irc_nick2', U => 'irc_user_name', R => 'irc_real_name', E => 'encoding', D => 'selected');
    my %flags = (cycle => 1, use_global => 2, use_ssl => 4, autoconnect => 8, use_proxy => 16, allow_invalid => 32);
    while (my $line = <$in>) {
        chomp $line;
        my ($key, $value) = $line =~ /^(\w)=(.*)$/ or next;
        if ($key eq 'N') {
            push @all, $n = { network => $value, servers => [], connect_commands => [], encoding => undef, selected => 0, flags => { map { $_ => 0 } keys %flags },
                              nickserv_password => undef, server_password => undef, map { $_ => undef } @text{qw(I i U R)} };
            $n->{autojoins} = bless [], 'HexChat::List::Network::AutoJoin';
        }
        next unless $n;
        if ($text{$key}) { $n->{ $text{$key} } = $value }
        elsif ($key eq 'P') { $n->{server_password} = $value }
        elsif ($key eq 'C') { push @{ $n->{connect_commands} }, $value }
        elsif ($key eq 'J') { my ($channel, $k) = split /,/, $value, 2; push @{ $n->{autojoins} }, { channel => $channel, key => $k // '' } }
        elsif ($key eq 'S') { my ($host, $port) = split m{/}, $value, 2; push @{ $n->{servers} }, { host => $host, port => $port // 6667 } }
        elsif ($key eq 'F') { $n->{flags}{$_} = $value & $flags{$_} ? 1 : 0 for keys %flags }
    }
    return @all;
}

package HexChat::List::Network::AutoJoin;
use overload '""' => sub { $_[0]->as_string }, 'bool' => sub { $_[0]->as_bool }, fallback => 1;
sub channels  { my @c = map { $_->{channel} } @{ $_[0] }; return @c }
sub keys      { my @k = map { $_->{key} } @{ $_[0] }; return @k }
sub pairs     { return map { ($_->{channel}, $_->{key}) } @{ $_[0] } }
sub as_hash   { return { $_[0]->pairs } }
sub as_array  { return [ map { +{%$_} } @{ $_[0] } ] }
sub as_bool   { return scalar @{ $_[0] } > 0 }
sub as_string {
    my ($self) = @_;
    my @keys = $self->keys;
    pop @keys while @keys && $keys[-1] eq '';
    return join(',', $self->channels) . (@keys ? ' ' . join ',', @keys : '');
}

# ── scripts ───────────────────────────────────────────────────────────
package HexChat;

sub register {
    my ($name, $version, $description, $shutdown) = @_;
    my $script = $current or return;
    return HexChat::print("$script->{file} has registered already") if $script->{listed};
    return HexChat::print("$script->{file}: a script needs a name") unless defined $name && length $name;
    $script->{name} = $name;
    $script->{shutdown} = _sub($shutdown) if defined $shutdown;
    $script->{listed} = _listed($script->{file}, $name, $description // '', $version // '');
    return;
}

sub _file {
    my ($name) = @_;
    $name =~ s/^\s+|\s+$//g;
    $name =~ s/^"(.*)"$/$1/;
    my $home = $ENV{HOME} // $ENV{USERPROFILE} // '';
    $name =~ s/^~(?=[\\\/])/$home/;
    if ($name !~ m{[/\\]}) {
        my $there = get_info('configdir') . "/addons/$name";
        $name = $there if -e $there;
    }
    return $name;
}

sub _load {
    my ($file) = @_;
    return HexChat::print("$file is loaded already") if $scripts{$file};
    open my $in, '<:raw', $file or return HexChat::print("Can't read $file: $!");
    my $code = do { local $/; <$in> };
    close $in;
    (my $package = $file) =~ s{^.*[/\\]|\.[^.]*$}{}g;
    $package =~ s/\W/_/g;
    $package = "_$package" if $package =~ /^\d/;
    $package = "HexChat::Script::$package";
    $package .= '_' while $packages{$package};
    $packages{$package} = 1;
    my $script = $scripts{$file} = { file => $file, package => $package, hooks => {}, running => 1 };
    local $current = $script;
    _compile($package, $file, $code);
    my $why = $@;
    --$script->{running};
    return _forget($script) if $script->{gone};
    return if !$why;
    _unload($file);
    HexChat::print("Can't load $file:\n$why");
}

sub _unload {
    my ($file) = @_;
    my $script = delete $scripts{$file} or return 0;
    _call($script, $script->{shutdown}) if $script->{shutdown};
    _unhook($_) for keys %{ $script->{hooks} };
    $script->{hooks} = {};
    _unlisted($script->{listed}) if $script->{listed};
    $script->{gone} = 1;
    _forget($script) if !$script->{running};
    return 1;
}

# Its functions go last, and what it hooked after it was unloaded.
sub _forget {
    my ($script) = @_;
    _unhook($_) for keys %{ $script->{hooks} };
    require Symbol;
    Symbol::delete_package($script->{package});
    delete $packages{ $script->{package} };
    return;
}

# The loaded script a person means: by its file, or the name it has given itself.
sub _loaded {
    my ($name) = @_;
    return undef if $name eq '';
    my $file = _file($name);
    return $file if $scripts{$file};
    for my $s (values %scripts) {
        return $s->{file} if $s->{file} =~ m{(?:^|[/\\])\Q$name\E$} || ($s->{name} // '') eq $name;
    }
    return undef;
}

sub _start {
    tie *STDOUT, 'HexChat::Output';
    tie *STDERR, 'HexChat::Output';
    $SIG{__WARN__} = sub { HexChat::print(join '', @_) };
    my $ours = sub { $_[1][1] // '' };
    hook_command(LOAD => sub {
        my $name = $ours->(@_);
        return EAT_NONE unless $name =~ /\.pl"?\s*$/i;
        _load(_file($name));
        return EAT_ALL;
    });
    my $all_again = sub { my @files = sort keys %scripts; _unload($_) for @files; _load($_) for @files; EAT_ALL };
    for my $command (qw(UNLOAD RELOAD PL_RELOAD)) {
        my $again = $command ne 'UNLOAD';
        hook_command($command => sub {
            my $name = $_[0][1] // '';
            return $all_again->() if $command eq 'PL_RELOAD' && $name eq '';
            my $file = _loaded($name);
            if (!defined $file) {
                return EAT_NONE unless $name =~ /\.pl$/i;
                HexChat::print("$name isn't loaded");
                return EAT_ALL;
            }
            _unload($file);
            _load($file) if $again;
            return EAT_ALL;
        });
    }
    hook_command(UNLOADALL => sub { _unload($_) for keys %scripts; EAT_ALL }, { help_text => 'Usage: /UNLOADALL, unloads all Perl scripts' });
    hook_command(RELOADALL => $all_again, { help_text => 'Usage: /RELOADALL, reloads all Perl scripts' });
    hook_command(PL => sub {
        my $code = $ours->(@_);
        my @got = _compile('HexChat::Script::_pl', '/pl', "no strict;\n#line 1 \"/pl\"\n$code");
        if ($@) { HexChat::print($@) }
        elsif (@got) {
            require Data::Dumper;
            local ($Data::Dumper::Terse, $Data::Dumper::Sortkeys, $Data::Dumper::Useqq) = (1, 1, 0);
            HexChat::print(join ', ', map { my $s = ref $_ ? Data::Dumper::Dumper($_) : $_ // 'undef'; chomp $s; $s } @got);
        }
        return EAT_ALL;
    }, { help_text => 'Usage: /PL <perl code>, runs it' });
    my $dir = get_info('configdir') . '/addons';
    opendir my $in, $dir or return;
    _load("$dir/$_") for sort grep { /\.pl$/i } readdir $in;
}

sub _end { _unload($_) for keys %scripts }

# ── what's printed without us ──
package HexChat::Output;
sub TIEHANDLE { return bless { text => '' }, shift }
sub PRINT {
    my $self = shift;
    $self->{text} .= join(defined $, ? $, : '', map { $_ // '' } @_) . (defined $\ ? $\ : '');
    HexChat::print($1) while $self->{text} =~ s/^([^\n]*)\n//;
    return 1;
}
sub PRINTF { my $self = shift; my $format = shift; return $self->PRINT(sprintf $format, @_) }
sub WRITE  { my ($self, $text, $length, $from) = @_; $self->PRINT(substr $text, $from // 0, $length // length $text); return $length // length $text }
sub BINMODE { 1 }
sub FILENO  { undef }
sub CLOSE   { 1 }

1;

# SPDX-License-Identifier: MIT
# Every function a Perl script has, used: tests/plugin-perl.py reads what's
# written to the file it names.
use HexChat qw(:all);
$undeclared = 'no strict here';

open my $out, '>', $ENV{PTEST_OUT} or die "no file: $!";
sub note { my $line = "$_[0]\n"; utf8::encode($line) if utf8::is_utf8($line); syswrite $out, $line }
sub check { my ($ok, $what) = @_; note(($ok ? 'ok ' : 'FAIL ') . $what . ' line ' . (caller)[2]) }
sub is { my ($got, $want, $what) = @_; check(defined $got && $got eq $want, "$what: " . ($got // 'undef')) }

check(!defined register('ptest_pl', '1.5', 'Tests Perl', \&bye), 'register');
sub bye { note('shut down') }
is(__PACKAGE__, 'HexChat::Script::ptest', 'package');
check(__FILE__ =~ /ptest\.pl$/, 'file');
is(join(',', PRI_HIGHEST, PRI_HIGH, PRI_NORM, PRI_LOW, PRI_LOWEST), '127,64,0,-64,-128', 'priorities');
is(join(',', EAT_NONE, EAT_HEXCHAT, EAT_XCHAT, EAT_PLUGIN, EAT_ALL, KEEP, REMOVE), '0,1,1,2,3,1,0', 'answers');
is(join(',', FD_READ, FD_WRITE, FD_EXCEPTION, FD_NOTSOCKET), '1,2,4,8', 'flags');
check(defined &Xchat::print && defined &Nexchat::hook_command, 'its other names');
is(Xchat::get_info('version'), $HexChat::VERSION, 'version');

hook_command('ptest', sub {
    my ($word, $eol, $data) = @_;
    is("@$word", 'ptest a b c', 'words');
    is($eol->[1], 'a b c', 'word_eol');
    is($data->{x}, 'y', 'data');

    is(get_info('channel'), '#demo', 'channel');
    check(!defined get_info('nope') && !defined get_info('away'), 'no info');
    is(get_info('id') >= 0 ? 1 : 0, 1, 'id');
    is(get_prefs('input_command_char'), '/', 'a pref');
    check(get_prefs('text_max_lines') > 0 && !defined get_prefs('nope'), 'prefs');
    is(nickcmp('A[', 'a{'), 0, 'nickcmp');
    is(strip_code("\00304\002te\cGs\017t"), "te\cGst", 'strip_code') if 0;
    { my $s = "\00304\002test"; strip_code($s); is($s, 'test', 'strip_code in place') }

    my $here = get_context();
    check($here == find_context('#DEMO') && !defined find_context('#nowhere'), 'find_context');
    check(set_context($here) && !set_context('#nowhere') && set_context('#demo'), 'set_context');
    my ($row) = grep { $_->{context} == $here } get_list('channels');
    is($row->{channel}, '#demo', 'get_list channels');
    is($row->{type}, 2, 'its type');
    my @users = get_list('users');
    check(@users > 2 && scalar(get_list('users')) == @users, 'get_list users');
    { my $said = ''; local $SIG{__WARN__} = sub { $said = shift }; my @none = get_list('nope'); check(!@none && $said =~ /isn't a list/, 'no such list') }
    is(user_info('alice')->{nick}, 'alice', 'user_info');
    is(user_info()->{nick}, get_info('nick'), 'user_info of us');
    check(!defined user_info('nobody'), 'user_info of nobody');
    is(context_info()->{topic}, get_info('topic'), 'context_info');
    check(!defined context_info(12345678), 'context_info of nowhere');
    my ($net) = get_list('networks');
    is($net->{network}, 'Tést', 'get_list networks') if $net;
    is("$net->{autojoins}", '#a,#b key', 'autojoins');
    is($net->{servers}[0]{host}, 'irc.example.org', 'servers');
    check($net->{flags}{autoconnect} && !$net->{flags}{use_ssl}, 'network flags');

    is(HexChat::print('one line'), 1, 'print');
    is(HexChat::print(['two ', 'parts'], '#demo'), 1, 'print there');
    is(HexChat::print('x', '#nowhere'), 0, 'print nowhere');
    HexChat::printf('%s=%03d', 'k', 7);
    command('say from perl ☺');
    commandf('say %s', 'formatted');
    command(['echo first', 'echo second']);
    is(emit_print('Channel Message', 'robot', 'emitted é'), 1, 'emit_print');
    is(emit_print('No Such', 'x'), 0, 'no such event');
    send_modes([qw(alice bob carol)], '+', 'v', 2);
    print 'half ';
    print "a line\n";
    warn "careful\n";

    is(plugin_pref_set('s', "a\nb é"), 1, 'plugin_pref_set');
    plugin_pref_set('n', -1);
    is(plugin_pref_get('s'), "a\nb é", 'plugin_pref_get');
    is(join(',', sort keys %{ plugin_pref_list() }), 'n,s', 'plugin_pref_list');
    plugin_pref_delete('s');
    check(!defined plugin_pref_get('s'), 'plugin_pref_delete');

    my $hook = hook_command('never', sub { note('FAIL never') }, { data => 'its data' });
    is(unhook($hook), 'its data', 'unhook');
    check(!defined unhook($hook), 'unhook again');
    command('never') if 0;

    my $times = 0;
    hook_timer(20, sub { is($_[0], 'td', 'timer data'); ++$times < 2 ? KEEP : (note('timer over'), REMOVE)[1] }, { data => 'td' });
    my $self;
    $self = hook_timer(20, sub { unhook($self); note('unhooked by itself'); KEEP });
    pipe(my $r, my $w);
    syswrite $w, "hey\n";
    hook_fd($r, sub { my ($fh, $flags, $d) = @_; is(scalar(<$fh>), "hey\n", 'fd'); is("$flags$d", '1d', 'fd flags'); close $w; REMOVE }, { data => 'd' });
    note('done');
    return EAT_ALL;
}, { data => { x => 'y' }, help_text => 'Usage: /ptest, to test Perl' });

hook_command('pdie', sub { die "on purpose\n" });
hook_command('pexit', sub { exit 1 });
hook_command('pself', sub { command('unload ptest.pl'); command('pdie'); note('still here'); EAT_ALL });
hook_print('Channel Message', sub { my ($w, $d) = @_; return $w->[1] =~ /swallow/ ? EAT_ALL : EAT_NONE }, { data => 1, priority => PRI_HIGH });
hook_server('PRIVMSG', 'server');
sub server { my ($w) = @_; $_[1][3] =~ /not from the server/ ? EAT_ALL : EAT_NONE }

package Inner::Package;
sub inner { HexChat::print('from an inner package'); HexChat::EAT_ALL }
HexChat::hook_command('pinner', 'inner');
__END__
this isn't Perl (

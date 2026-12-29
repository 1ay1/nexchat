# Perl scripts: perl.c, and lib/HexChat.pm built into it
module_header = custom_target(
  input: 'lib/HexChat.pm', output: 'perl-module.h',
  command: [find_program('python3'), files('embed.py'), '@OUTPUT@', '@INPUT@', 'perl_module'])

# how to build with this perl, and where its library is: perl knows
perl = find_program(get_option('with-perl'))
perl_says = {}
foreach what : ['ccopts', 'ldopts']
  perl_says += {what: run_command(perl, '-MExtUtils::Embed', '-e', what, check: true).stdout().split()}
endforeach

# only what is about perl: the rest is how perl itself was built
perl_args = ['-DNX_VERSION="@0@"'.format(meson.project_version()), '-Wno-strict-prototypes']
foreach arg : perl_says['ccopts']
  perl_args += arg.startswith('-I') or arg.startswith('-D') ? [arg] : []
endforeach
perl_link = []
rpath = ''
foreach arg : perl_says['ldopts']
  if arg.startswith('-Wl,-rpath,')
    rpath = arg.replace('-Wl,-rpath,', '')
  elif arg.startswith('-L') or arg.startswith('-l')
    perl_link += arg
  endif
endforeach

if not cc.links('#include <EXTERN.h>\n#include <perl.h>\nint main (void) { return perl_alloc () == 0; }',
    args: perl_args + perl_link)
  error('this perl has no headers or library to build with: install them, or -Dwith-perl=false')
endif

perl_plugin = shared_module('perl', 'perl.c', module_header,
  c_args: perl_args,
  link_args: perl_link,
  dependencies: nx_plugin_dep,
  name_prefix: '',
  vs_module_defs: 'perl.def',
  install: true,
  install_dir: plugindir,
  build_rpath: rpath,
  install_rpath: rpath)

if have_tui
  test('perl', find_program('sh'), timeout: 120,
    args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'plugin-perl.py', perl_plugin])
endif

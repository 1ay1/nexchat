# A connection, as a jaal stream. system.hpp has what's different on Windows.

net_deps = [nx_irc_dep, dependency('threads')]
if system == 'windows'
  net_deps += [cc.find_library('ws2_32'), cc.find_library('crypt32')]
endif
nx_net = static_library('nx_net',
  'proxy.cpp',
  'socket.cpp',
  'backlog.cpp',
  'transport.cpp',
  'link.cpp',
  'fetch.cpp',
  'identd.cpp',
  cpp_args: fe_std,
  dependencies: net_deps + [libssl_dep],
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_net_dep = declare_dependency(
  link_with: nx_net,
  include_directories: include_directories('.'),
  dependencies: net_deps,
)

if system != 'windows'
  test('net', executable('net-tests', 'tests.cpp',
    cpp_args: fe_cpp_args,
    dependencies: [nx_net_dep, libssl_dep],
    link_with: jaal_proj.target('jaal'),
    override_options: ['cpp_std=none'],
  ), timeout: 120)   # a resolver may take half a minute over a name that is not there
endif

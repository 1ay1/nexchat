# What a network looks like from here. No socket and no clock.

nx_client = static_library('nx_client',
  'text.cpp',
  'encoding.cpp',
  'network.cpp',
  'people.cpp',
  'regain.cpp',
  'messages.cpp',
  'metadata.cpp',
  'bouncer.cpp',
  'numerics.cpp',
  'commands.cpp',
  cpp_args: fe_std,
  dependencies: [nx_irc_dep, dependency('iconv', required: false)],
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_client_dep = declare_dependency(
  link_with: nx_client,
  include_directories: include_directories('.'),
  dependencies: [nx_irc_dep, dependency('iconv', required: false)],
)

test('client', executable('client-tests', 'tests.cpp',
  cpp_args: fe_std,
  dependencies: nx_client_dep,
  override_options: ['cpp_std=none'],
))

# with the connections
nx_hub = static_library('nx_hub', 'hub.cpp',
  cpp_args: fe_std,
  dependencies: [nx_client_dep, nx_net_dep],
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_hub_dep = declare_dependency(
  link_with: nx_hub,
  dependencies: [nx_client_dep, nx_net_dep],
)

if system != 'windows'
  test('hub', executable('hub-tests', 'hub-tests.cpp',
    cpp_args: fe_cpp_args,
    dependencies: nx_hub_dep,
    link_with: jaal_proj.target('jaal'),
    override_options: ['cpp_std=none'],
  ), timeout: 60)
endif

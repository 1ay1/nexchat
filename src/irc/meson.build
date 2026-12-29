# The protocol, with no socket and no clock in it.

nx_irc = static_library('nx_irc',
  'message.cpp',
  'isupport.cpp',
  'scram.cpp',
  'login.cpp',
  cpp_args: fe_std,
  dependencies: libssl_dep,
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_irc_dep = declare_dependency(
  link_with: nx_irc,
  include_directories: include_directories('.'),
)

test('irc', executable('irc-tests', 'tests.cpp',
  cpp_args: fe_std,
  dependencies: nx_irc_dep,
  override_options: ['cpp_std=none'],
))

# Files and chats straight between two people (DCC): what there is, as a pure
# model, and each one's connection.

nx_dcc = static_library('nx_dcc', 'request.cpp', 'file.cpp', 'wire.cpp', 'transfers.cpp',
  cpp_args: fe_std,
  dependencies: nx_hub_dep,
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_dcc_dep = declare_dependency(
  link_with: nx_dcc,
  dependencies: nx_hub_dep,
)

if system != 'windows'
  test('dcc', executable('dcc-tests', 'tests.cpp',
    cpp_args: fe_std,
    dependencies: nx_dcc_dep,
    override_options: ['cpp_std=none'],
  ), timeout: 60)
endif

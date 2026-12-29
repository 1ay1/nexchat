# The files people have (hexchat.conf, servlist.conf…), read and written.

nx_store = static_library('nx_store', 'store.cpp',
  cpp_args: fe_std,
  dependencies: nx_hub_dep,
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_store_dep = declare_dependency(
  link_with: nx_store,
  include_directories: include_directories('.'),
  dependencies: nx_hub_dep,
)

if system != 'windows'
  test('store', executable('store-tests', 'tests.cpp',
    cpp_args: fe_std,
    dependencies: nx_store_dep,
    override_options: ['cpp_std=none'],
  ))
endif

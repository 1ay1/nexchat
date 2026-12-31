# nexchat without a UI, as a jaal program: the UIs (mayag's and maya's jaal
# programs) have it as their child.

nx_app = static_library('nx_app', 'core.cpp', 'prefs.cpp', 'text_events.cpp', 'narrate.cpp', 'command_docs.cpp', 'logs.cpp', 'hooks.cpp', 'tab_options.cpp', 'link_command.cpp', 'exec.cpp', 'transfers.cpp',
  cpp_args: fe_cpp_args + ['-DNX_VERSION="' + meson.project_version() + '"'],
  dependencies: [nx_store_dep, nx_dcc_dep, nx_keyring_dep],
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_app_dep = declare_dependency(
  link_with: [nx_app, jaal_proj.target('jaal')],
  include_directories: include_directories('.'),
  dependencies: [nx_store_dep, nx_dcc_dep, nx_keyring_dep],
)

if system != 'windows'
  test('app', executable('app-tests', 'tests.cpp',
    cpp_args: fe_cpp_args + (use_dbus ? ['-DNX_BUS_CONF="' + meson.project_source_root() / 'tests/private-bus.conf' + '"'] : []),
    dependencies: nx_app_dep,
    override_options: ['cpp_std=none'],
  ), timeout: 60)
endif

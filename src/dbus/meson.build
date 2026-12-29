# D-Bus, as much of it as a Linux desktop needs asked, without libdbus.

if not use_dbus
  subdir_done()
endif

nx_dbus = static_library('nx_dbus', 'wire.cpp', 'bus.cpp',
  cpp_args: fe_std,
  dependencies: nx_hub_dep,
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_dbus_dep = declare_dependency(
  link_with: nx_dbus,
  include_directories: include_directories('.'),
  dependencies: nx_hub_dep,
)

test('dbus', executable('dbus-tests', 'tests.cpp',
  cpp_args: fe_cpp_args + ['-DNX_BUS_CONF="' + meson.project_source_root() / 'tests/private-bus.conf' + '"'],
  dependencies: nx_dbus_dep,
  link_with: jaal_proj.target('jaal'),
  override_options: ['cpp_std=none'],
), timeout: 60)

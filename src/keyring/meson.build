# Passwords where the system keeps them, for who wants that (net_keyring).

nx_keyring = static_library('nx_keyring', 'id.cpp', use_dbus ? 'secret-service.cpp' : 'none.cpp',
  cpp_args: fe_std,
  dependencies: use_dbus ? nx_dbus_dep : [],
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_keyring_dep = declare_dependency(
  link_with: nx_keyring,
  dependencies: use_dbus ? nx_dbus_dep : [],
)

if use_dbus
  keyring_tests = executable('keyring-tests', 'tests.cpp',
    cpp_args: fe_cpp_args + ['-DNX_BUS_CONF="' + meson.project_source_root() / 'tests/private-bus.conf' + '"'],
    dependencies: nx_keyring_dep,
    override_options: ['cpp_std=none'],
  )
  test('keyring', keyring_tests, timeout: 60)
  foreach name, daemon : {'gnome': 'gnome-keyring-daemon', 'kwallet': 'ksecretd'}
    test('keyring-' + name, find_program('sh'), args: [files('../../tests/keyring.sh'), keyring_tests, daemon], timeout: 90)
  endforeach
endif

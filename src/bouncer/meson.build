# A soju of our own, and which bouncers there are.

nx_bouncer = static_library('nx_bouncer', 'process.cpp', 'soju.cpp', 'networks.cpp', 'probe.cpp',
  cpp_args: fe_std,
  dependencies: nx_store_dep,
  override_options: ['cpp_std=none', 'warning_level=3'],
)
nx_bouncer_dep = declare_dependency(
  link_with: nx_bouncer,
  dependencies: nx_store_dep,
)

if system != 'windows'
  test('bouncer', executable('bouncer-tests', 'tests.cpp',
    cpp_args: fe_std,
    dependencies: nx_bouncer_dep,
    override_options: ['cpp_std=none'],
  ), timeout: 120)
endif

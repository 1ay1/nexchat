# What plugins are written against, and who runs them (host.cpp, built into
# the program: ../next).

nx_plugin_dep = declare_dependency(include_directories: include_directories('.'))

if get_option('plugin')
  if get_option('install-hexchat-compat')
    install_headers('hexchat-plugin.h', 'nexchat-plugin.h')
  else
    # nexchat-plugin.h includes it: under our own directory instead
    install_headers('hexchat-plugin.h', subdir: 'nexchat')
    install_headers('nexchat-plugin.h')
  endif
endif

if system != 'windows'
  test_plugin = shared_module('test-plugin', '../../tests/plugin-host.c',
    name_prefix: '',
    dependencies: nx_plugin_dep,
  )
endif

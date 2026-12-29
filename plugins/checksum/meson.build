if not libssl_dep.found()
  error('checksum plugin requires openssl')
endif

shared_module('checksum', 'checksum.c',
  include_directories: include_directories('../../src/plugin'),
  dependencies: [libssl_dep, dependency('threads')],
  gnu_symbol_visibility: 'hidden',
  install: true,
  install_dir: plugindir,
  name_prefix: '',
  vs_module_defs: 'checksum.def',
)

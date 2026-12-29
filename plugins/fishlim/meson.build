if not libssl_dep.found()
  error('fish plugin requires openssl')
endif

# Run tests
subdir('tests')

fishlim_sources = [
  'dh1080.c',
  'fish.c',
  'utils.c',
  'irc.c',
  'keystore.c',
  'plugin_hexchat.c'
]

fishlim_plugin = shared_module('fishlim', fishlim_sources,
  include_directories: include_directories('../../src/plugin'),
  dependencies: libssl_dep,
  gnu_symbol_visibility: 'hidden',
  install: true,
  install_dir: plugindir,
  name_prefix: '',
  vs_module_defs: 'fishlim.def',
  link_args: portable ? ['-Wl,--exclude-libs,ALL'] : [],   # OpenSSL is in it: not for Python's ssl to find
)

if have_tui and system != 'windows'
  test('plugin-fish', find_program('sh'),
    args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'plugin-fish.py', fishlim_plugin],
    timeout: 120,
  )
endif

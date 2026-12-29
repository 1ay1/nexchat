# Plugins ask for hexchat-plugin or nexchat-plugin: both say the same. Without
# the HexChat names the header is in a directory of its own.
compat = get_option('install-hexchat-compat')

foreach package : compat ? ['nexchat', 'hexchat'] : ['nexchat']
  configure_file(input: 'nexchat-plugin.pc.in', output: package + '-plugin.pc',
    configuration: {
      'VERSION': meson.project_version(),
      'prefix': get_option('prefix'),
      'plugins': '${prefix}' / plugindir,
      'headers': '${prefix}' / get_option('includedir') / (compat ? '' : 'nexchat'),
    },
    install_dir: get_option('libdir') / 'pkgconfig')
endforeach

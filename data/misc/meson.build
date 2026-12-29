share = get_option('datadir')

desktop_entry = configure_file(
  input: 'io.github.nexchat.desktop.in', output: '@BASENAME@',
  configuration: {'command': use_dbus ? 'nexchat --existing' : 'nexchat'},
  install_dir: share / 'applications')
checker = find_program('desktop-file-validate', required: false)
if checker.found()
  test('desktop entry', checker, args: desktop_entry)
endif

if use_dbus
  # lets D-Bus start nexchat when a remote script calls it
  configure_file(
    input: 'nexchat.service.in', output: 'io.github.nexchat.service.service',
    configuration: {'program': get_option('prefix') / get_option('bindir') / 'nexchat'},
    install_dir: share / 'dbus-1/services')
endif

if get_option('install-appdata')
  about = files('io.github.nexchat.appdata.xml')
  install_data(about, install_dir: share / 'metainfo')
  checker = find_program('appstreamcli', required: false)
  if checker.found()
    test('app store entry', checker, args: ['validate', '--no-net', about])
  endif
endif

# one entry per plugin, for distributions that package them apart
if get_option('plugin') and get_option('install-plugin-metainfo')
  about_plugins = {
    'checksum': 'SHA-256 sums of the files you send and receive',
    'fishlim': 'Encrypted chats with FiSH keys',
    'lua': 'Scripts in Lua',
    'perl': 'Scripts in Perl',
    'python': 'Scripts in Python',
    'sysinfo': 'A command that tells what your computer is',
  }
  foreach name, summary : about_plugins
    if plugins[name]
      configure_file(
        input: 'io.github.nexchat.Plugin.metainfo.xml.in',
        output: 'io.github.nexchat.Plugin.@0@.metainfo.xml'.format(name),
        configuration: {'plugin': name, 'summary': summary},
        install_dir: share / 'metainfo')
    endif
  endforeach
endif

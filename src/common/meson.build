common_sources = [
  'cfgfiles.c',
  'chanopt.c',
  'ctcp.c',
  'dcc.c',
  'hexchat.c',
  'history.c',
  'ignore.c',
  'inbound.c',
  'modes.c',
  'network.c',
  'nickcomp.c',
  'notify.c',
  'outbound.c',
  'plugin.c',
  'plugin-identd.c',
  'plugin-timer.c',
  'proto-irc.c',
  'scram.c',
  'sending.c',
  'server.c',
  'sendq.c',
  'sts.c',
  'batch.c',
  'label.c',
  'metadata.c',
  'replay.c',
  'bouncer.c',
  'bncprobe.c',
  'mybouncer.c',
  'cmdinfo.c',
  'cmddocs.c',
  'servlist.c',
	'text.c',
  'tree.c',
  'url.c',
  'userlist.c',
  'rfccase.c',
  'util.c'
]

common_sysinfo_deps = []

common_deps = [
  libgio_dep,
] + global_deps

common_includes = [
  config_h_include,
  include_directories('.')
]

common_cflags = [
  '-DHAVE_CONFIG_H',
]

if host_machine.system() == 'windows'
  common_deps += [
    cc.find_library('ws2_32'), # winsock
    cc.find_library('winmm'), # playsound
  ]
  common_sysinfo_deps += [
    cc.find_library('wbemuuid'), # sysinfo
  ]

  common_sources += ['sysinfo/win32/backend.c', 'remote-win32.c']
  common_includes += include_directories('sysinfo')
endif

make_te = find_program('make-te.py')

textevents = custom_target('textevents',
  input: 'textevents.in',
  output: ['textevents.h', 'textenums.h'],
  command: [make_te, '@INPUT@', '@OUTPUT0@', '@OUTPUT1@']
)

# TODO:
#   LOOKUPD
#   SIGACTION

if libssl_dep.found()
  common_sources += ['ssl.c', 'httpget.c']
  common_deps += libssl_dep
endif

if use_dbus
  subdir('dbus')
  common_deps += hexchat_dbus_dep
  common_includes += include_directories('dbus')
endif

if get_option('plugin')
  common_deps += libgmodule_dep
  if get_option('install-hexchat-compat')
    install_headers('hexchat-plugin.h', 'nexchat-plugin.h')
  else
    # nexchat-plugin.h includes it: under our own directory instead
    install_headers('hexchat-plugin.h', subdir: 'nexchat')
    install_headers('nexchat-plugin.h')
  endif
endif

hexchat_common = static_library('hexchatcommon',
  sources: [textevents] + common_sources,
  include_directories: config_h_include,
  dependencies: common_deps + common_sysinfo_deps,
  c_args: common_cflags,
  pic: true
)

hexchat_common_dep = declare_dependency(
  sources: [textevents],
  link_with: hexchat_common,
  include_directories: common_includes,
  compile_args: common_cflags,
  # hexchat.h includes <openssl/ssl.h>, so every frontend needs its include
  # path too (Homebrew keeps OpenSSL out of the default search path)
  dependencies: libssl_dep.found() ? [libgio_dep, libssl_dep] : [libgio_dep],
)

# which person a few letters mean (no server, no UI)
test('nickcomp', executable('nickcomp-test',
  sources: ['../../tests/nickcomp-test.c', 'nickcomp.c', 'rfccase.c'],
  include_directories: include_directories('.'),
  dependencies: libgio_dep,
))

hexchat_plugin_dep = declare_dependency(
  include_directories: common_includes,
  compile_args: common_cflags,
  dependencies: global_deps,
)

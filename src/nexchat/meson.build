# nexchat, the program: the core, and the UIs that were built (a window, a
# terminal). `nexchat --tui` is the terminal, and so is nexchat-tui, a link to it.

if ui_defs.length() == 0
  subdir_done()
endif

nexchat_sources = []
nexchat_ldflags = []
if host_machine.system() == 'windows'
  nexchat_ldflags += '-Wl,-e,mainCRTStartup'
  # nexchat.exe's icon and version info (VERSIONINFO wants a,b,c,d)
  ver = (meson.project_version() + '.0.0.0').split('.')
  rc = configure_file(input: '../../win32/nexchat.rc.in', output: 'nexchat.rc',
    configuration: {
      'VERSION': meson.project_version(),
      'COMMA_VERSION': ','.join([ver[0], ver[1], ver[2], ver[3]]),
      'ICON': (meson.project_source_root() / 'data' / 'icons' / 'nexchat.ico').replace('\\', '/'),
    })
  nexchat_sources += import('windows').compile_resources(rc)
endif

nexchat = executable('nexchat',
  'launch.c',
  ui_calls_c,
  nexchat_sources,
  dependencies: [fe_core_dep, hexchat_common_dep] + ui_libs,
  c_args: ui_defs,
  link_args: nexchat_ldflags,
  link_language: 'cpp',
  install: true,
  win_subsystem: 'windows',     # no console window (there's no TUI there yet)
)

if ui_defs.contains('-DHAVE_TUI')
  nexchat_tui = custom_target('nexchat-tui', output: 'nexchat-tui', depends: nexchat,
    command: ['ln', '-sf', 'nexchat', '@OUTPUT@'], build_by_default: true)
  install_symlink('nexchat-tui', install_dir: get_option('bindir'), pointing_to: 'nexchat')

  # tests/tui-*.py: keys and mouse in a pty, with the seconds each may take
  tui_tests = {
    'tui-smoke': 90,
    'tui-netlist': 90,
    'tui-prefs': 90,
    'tui-chanlist': 90,
    'tui-lists': 90,
    'tui-transfers': 90,
    'tui-tools': 90,
    'tui-find': 90,
    'tui-keys': 90,
    'tui-tabs': 90,
    'tui-live': 90,
    'tui-fuzz': 180,
    'tui-preview': 90,
    'tui-history': 90,
    'tui-hooks': 90,
    'tui-hover': 90,
    'tui-cmdpop': 90,
    'tui-sizes': 180,
    'tui-app-theme': 150,
    'tui-paste': 90,
    'tui-bouncer-cert': 90,
    'tui-bouncer': 240,    # against real soju and Ergo (tests/bnc/fetch.sh; skipped without)
  }
  foreach name, seconds : tui_tests
    test(name, find_program('sh'),
      args: [files('../../tests/tui-smoke.sh'), nexchat_tui, name + '.py'],
      env: {'TUI_FUZZ_SEED': '3', 'TUI_FUZZ_STEPS': '300'},
      timeout: seconds,
    )
  endforeach
endif

if ui_defs.contains('-DHAVE_GUI')
  nexchat_gui = nexchat

  test('gui-smoke', find_program('sh'),
    args: [files('../../tests/gui-smoke.sh'), nexchat_gui],
    timeout: 120,
  )

  # a channel of thousands, then lines as fast as they come: never away from the
  # window for long
  if host_machine.system() != 'windows'
    test('flood', find_program('python3'),
      args: [files('../../tests/perf/flood.py'), nexchat_gui, '--check'],
      timeout: 120,
      is_parallel: false,
    )
  endif
endif

# the Linux tray icon, wherever there's a D-Bus to try it on
if host_machine.system() != 'windows' and ui_defs.contains('-DHAVE_GUI')
  test('tray', executable('tray-sni-test', '../../tests/tray-sni.c', '../fe-mayag/platform/tray-sni.c',
    include_directories: [config_h_include, include_directories('../fe-mayag/platform')],
    dependencies: libgio_dep,
  ))
endif

# nexchat, the program: the core, and the UIs that were built (a window, a
# terminal). `nexchat --tui` is the terminal, and so is nexchat-tui, a link to it.

next_version = '-DNX_VERSION="' + meson.project_version() + '"'
next_bus_args = use_dbus ? ['-DNX_SESSION_BUS'] : []
next_deps = [nx_app_dep, nx_bouncer_dep] + (use_dbus ? [nx_dbus_dep] : [])
next_libs = [fe_image_lib]
next_defs = []

# each UI's own files are compiled with its names for the nx_ui_* functions
# (ui-names.h), so in a library of their own
if have_gui
  desktop_test = []
  next_deps += libssl_dep         # its version, in About
  if system == 'windows'
    desktop = files('desktop-windows.cpp')
  elif system == 'darwin'
    add_languages('objc', native: false)
    desktop = files('desktop-mac.cpp', '../fe-mayag/platform/mac.m')
  else
    desktop = files('desktop-linux.cpp', 'tray-linux.cpp')
    desktop_test = files('desktop-test.cpp')
  endif
  window_inc = include_directories('../app/shell', '../fe-core', '../fe-mayag', '../fe-mayag/app', '../fe-mayag/app/windows',
    '../fe-mayag/platform', '../fe-mayag/widgets')
  # all of mayag is compiled in each file that runs the window: 4 GB of memory
  # with -g, and three of them at once are more than a build machine has
  window_args = mayag_args + next_bus_args + ['-DNX_UI_GUI', next_version, '-g0']
  next_libs += static_library('next_window', 'window.cpp', desktop, ui_names_h, logo_h,
    include_directories: window_inc,
    dependencies: next_deps + mayag_deps,
    cpp_args: window_args,
    objc_args: ['-fobjc-arc', '-DNX_UI_GUI'],
    override_options: ['cpp_std=none', 'optimization=' + draw_opt],
  )
  # the window driven by its tests
  next_libs += static_library('next_window_test', 'window-test.cpp', desktop_test, ui_names_h, logo_h,
    include_directories: window_inc,
    dependencies: next_deps + mayag_deps,
    cpp_args: window_args + '-O1',
    override_options: ['cpp_std=none'],
  )
  next_libs += nexchat_gui_lib
  next_deps += mayag_deps
  next_defs += '-DHAVE_GUI'
endif
if have_tui
  next_libs += static_library('next_terminal', 'terminal.cpp', ui_names_h,
    include_directories: include_directories('../app/shell', '../fe-core', '../fe-maya/app', '../fe-maya/app/windows'),
    dependencies: next_deps + [tui_widgets_dep],
    cpp_args: fe_cpp_args + next_bus_args + ['-DNX_UI_TUI', next_version],
    override_options: ['cpp_std=none'],
  )
  next_libs += nexchat_tui_lib
  next_deps += tui_widgets_dep
  next_defs += '-DHAVE_TUI'
endif

shell_sources = files(
  '../app/shell/show.cpp',
  '../app/shell/commands.cpp',
  '../app/shell/lastlog.cpp',
  '../app/shell/catchup.cpp',
  '../app/shell/lookup.cpp',
  '../app/shell/image.cpp',
  '../app/shell/ask.cpp',
  '../app/shell/lists.cpp',
  '../app/shell/tools.cpp',
  '../app/shell/settings.cpp',
  '../app/shell/transfers.cpp',
  '../app/shell/bouncer.cpp',
  '../plugin/host.cpp',
  '../plugin/api.cpp',
  '../plugin/window.cpp',
)
next_sources = [files('main.cpp'), shell_sources] + (use_dbus ? files('remote.cpp') : [])

bundle = []
bundle_deps = []
if system == 'darwin'
  bundle = files('bundle-mac.cpp')
  bundle_deps = [dependency('appleframeworks', modules: ['CoreFoundation', 'Security'])]
endif
next_sources += bundle
next_deps += bundle_deps

next_link_args = []
if system == 'windows'
  next_link_args += '-Wl,-e,mainCRTStartup'
  foreach lib : ['shell32', 'ole32', 'uuid', 'winmm', 'wtsapi32']
    next_deps += cxx.find_library(lib)
  endforeach
  # nexchat.exe's icon and version info (VERSIONINFO wants a,b,c,d)
  ver = (meson.project_version() + '.0.0.0').split('.')
  rc = configure_file(input: '../../win32/nexchat.rc.in', output: 'nexchat.rc',
    configuration: {
      'VERSION': meson.project_version(),
      'COMMA_VERSION': ','.join([ver[0], ver[1], ver[2], ver[3]]),
      'ICON': (meson.project_source_root() / 'data' / 'icons' / 'nexchat.ico').replace('\\', '/'),
      'MANIFEST': (meson.project_source_root() / 'win32' / 'nexchat.manifest').replace('\\', '/'),
    })
  next_sources += import('windows').compile_resources(rc)
endif

# plugins call hexchat_* in the program (on Windows, through their handle); with
# every other name it has in the table too, that's 2 MB
if system == 'darwin'
  exports = ['-Wl,-exported_symbol,_hexchat_*']
elif system != 'windows'
  exports = ['-Wl,--dynamic-list=' + meson.current_source_dir() / 'exports.list']
else
  exports = []
endif

nexchat = executable('nexchat', next_sources, ui_calls_c,
  include_directories: include_directories('../app/shell', '../fe-core'),
  link_with: next_libs,
  dependencies: next_deps + (system == 'linux' ? [cc.find_library('dl', required: false)] : []),
  c_args: next_defs,
  cpp_args: fe_cpp_args + next_bus_args + next_defs + [next_version,
    '-DNX_PLUGIN_DIR="' + join_paths(get_option('prefix'), plugindir) + '"'],
  link_args: next_link_args + exports,
  link_depends: files('exports.list'),
  override_options: ['cpp_std=none'],
  install: true,
  install_rpath: portable ? '$ORIGIN/../lib/nexchat' : '',   # its own OpenSSL
  win_subsystem: 'windows',     # no console window (there's no terminal UI there yet)
)

# ── tests ────────────────────────────────────────────────────────────────

if system != 'windows'
  nexchat_text = executable('nexchat-text', 'text.cpp', shell_sources, bundle,
    include_directories: include_directories('../app/shell', '../fe-core'),
    link_with: fe_image_lib,
    dependencies: [nx_app_dep, nx_bouncer_dep] + bundle_deps + (system == 'linux' ? [cc.find_library('dl', required: false)] : []),
    cpp_args: fe_cpp_args + [next_version, '-DNX_PLUGIN_DIR="' + join_paths(get_option('prefix'), plugindir) + '"'],
    link_args: exports,
    link_depends: files('exports.list'),
    override_options: ['cpp_std=none'],
  )
  # tests/fake_ircd.py on the other end, or servers of their own
  text_tests = {
    'answers.sh': 90, 'batch.sh': 60, 'catchup.sh': 60, 'chathistory.sh': 60, 'chathistory-pages.sh': 60, 'cmd-suggest.sh': 30,
    'echo-message.sh': 60, 'hostile-bouncer.py': 60, 'hostile-text.sh': 60, 'lastlog-logs.sh': 60,
    'login-robust.py': 120, 'metadata.sh': 90, 'migrate-config.sh': 30, 'modern.sh': 120, 'multiline.sh': 90,
    'net-robust.py': 90, 'playback.sh': 180, 'prefs-roundtrip.py': 120, 'redact.sh': 120, 'reply.sh': 60, 'sendq.sh': 60,
    'servlist-roundtrip.py': 60, 'smart-filter.sh': 60, 'smoke-text.sh': 60, 'sts.py': 60, 'typing-chat.sh': 120,
    # real soju, ZNC and Ergo (tests/bnc/fetch.sh gets them; skipped without)
    'bouncers.sh': 480, 'bouncers-search.sh': 300, 'bouncers-soju.sh': 480, 'ergo-live.sh': 90, 'mybouncer.sh': 240,
  }
  foreach script, seconds : text_tests
    test(script.split('.')[0], find_program(script.endswith('.py') ? 'python3' : 'sh'),
      args: [files('../../tests' / script), nexchat_text],
      timeout: seconds,
    )
  endforeach
endif

if have_tui
  nexchat_tui = custom_target('nexchat-tui', output: 'nexchat-tui', depends: nexchat,
    command: ['ln', '-sf', 'nexchat', '@OUTPUT@'], build_by_default: true)
  install_symlink('nexchat-tui', install_dir: get_option('bindir'), pointing_to: 'nexchat')

  # tests/tui-*.py: keys and mouse in a pty
  foreach name : ['app-theme', 'bouncer', 'bouncer-cert', 'chanlist', 'cmdpop', 'find', 'fuzz', 'history', 'hooks', 'hostile', 'hover',
                  'keys', 'lists', 'live', 'netlist', 'paste', 'prefs', 'preview', 'sizes', 'smoke', 'tabs', 'tools', 'transfers']
    test('tui-' + name, find_program('sh'),
      args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'tui-' + name + '.py'],
      env: {'TUI_FUZZ_SEED': '3', 'TUI_FUZZ_STEPS': '300'},
      timeout: 240,
    )
  endforeach
  test('plugins', find_program('sh'),
    args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'plugin-host.py', test_plugin],
    timeout: 120,
  )
endif

if have_gui
  test('gui-smoke', find_program('sh'),
    args: [files('../../tests/gui-smoke.sh'), nexchat],
    timeout: 120,
  )
  if use_dbus
    test('desktop', find_program('sh'),
      args: [files('../../tests/desktop-bus.sh'), nexchat],
      timeout: 120,
    )
  endif
  # a channel of thousands, then lines as fast as they come: never away from the
  # window for long
  if system != 'windows'
    test('flood', find_program('python3'),
      args: [files('../../tests/perf/flood.py'), nexchat, '--check'],
      timeout: 120,
      is_parallel: false,
    )
    test('window-speed', find_program('python3'),
      args: [files('../../tests/perf/window.py'), nexchat, '--check'],
      timeout: 240, is_parallel: false,
    )
  endif
endif

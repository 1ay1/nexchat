# nexchat, the window: the UI drawn with mayag (third_party/mayag)
#
#   app/        the program: its model, input, view, and what the core tells it;
#               windows/ has the ones it opens (Preferences, Network List, ...)
#   platform/   what's macOS's, Windows's or the desktop's
#   widgets/    the kit (MIT, see widgets/LICENSE.MIT)

if gui_opt.disabled() or not fe_core_ok
  subdir_done()
endif

# mayag is headers only
mayag_args = fe_cpp_args + ['-isystem', third_party / 'mayag/include']
mayag_deps = []
if host_machine.system() == 'windows'
  mayag_args += ['-DMAYAG_WITH_WIN32', '-DMAYAG_WITH_D3D12', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX']
  foreach l : ['user32', 'gdi32', 'imm32', 'shell32', 'd2d1', 'dwrite', 'd3d12', 'dxgi', 'd3dcompiler']
    mayag_deps += cxx.find_library(l)
  endforeach
elif host_machine.system() == 'darwin'
  mayag_args += ['-DMAYAG_WITH_COCOA', '-DMAYAG_WITH_METAL']
  mayag_deps += dependency('appleframeworks',
    modules: ['Cocoa', 'CoreFoundation', 'CoreGraphics', 'Metal', 'QuartzCore', 'Foundation', 'Security', 'Network', 'UserNotifications'])
  mayag_deps += cxx.find_library('objc')
else
  mayag_args += ['-DMAYAG_WITH_WAYLAND']
  mayag_deps += cxx.find_library('dl', required: false)
endif

logo_conf = configuration_data()
logo_conf.set('NEXCHAT_LOGO_SVG', fs.read('../../data/icons/nexchat.svg'))
logo_h = configure_file(input: 'logo_svg.hpp.in', output: 'logo_svg.hpp', configuration: logo_conf)

gui_platform = files('platform/desktop.c', 'platform/spell_native.cpp')
if host_machine.system() == 'windows'
  gui_platform += files('platform/tray-win32.c')
elif host_machine.system() != 'darwin'
  gui_platform += files('platform/tray-sni.c', 'platform/dbus.c')
endif
if host_machine.system() == 'darwin'
  add_languages('objc', native: false)
  gui_platform += files('platform/mac.m', 'platform/maccore.c')
  gui_platform += files('app/macmenu.cpp')
endif

nexchat_gui_lib = static_library('nexchat_gui',
  'app/launch.c',
  'app/hooks.cpp',
  'app/windows/tools.cpp',
  'app/windows/prefs.cpp',
  'app/windows/pickers.cpp',
  'app/windows/bouncers.cpp',
  'app/app.cpp',
  'app/input.cpp',
  'app/keys.cpp',
  'app/menus.cpp',
  'app/mouse.cpp',
  'app/navigate.cpp',
  'app/tray.cpp',
  'app/windows/netlist.cpp',
  'app/testing.cpp',
  gui_platform,
  logo_h,
  include_directories: include_directories('app', 'app/windows', 'platform', 'widgets'),
  dependencies: [ui_dep] + mayag_deps,
  c_args: '-DNX_UI_GUI',
  objc_args: ['-fobjc-arc', '-DNX_UI_GUI'],
  cpp_pch: 'pch/gui_pch.hpp',
  cpp_args: mayag_args + ['-DNX_UI_GUI', '-DNX_VERSION="' + meson.project_version() + '"'],
  override_options: ['cpp_std=none', 'optimization=2', 'b_ndebug=true'],
)
ui_libs += declare_dependency(link_with: nexchat_gui_lib, dependencies: mayag_deps)
ui_defs += '-DHAVE_GUI'

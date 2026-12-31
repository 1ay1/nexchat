# nexchat, the window: the UI drawn with mayag (third_party/mayag)
#
#   app/        the program: its model, input, view, and what the core tells it;
#               windows/ has the ones it opens (Preferences, Network List, ...)
#   platform/   what's macOS's, Windows's or the desktop's
#   widgets/    the kit

if gui_opt.disabled()
  subdir_done()
endif

# mayag is headers only
mayag_args = fe_cpp_args + ['-isystem', third_party / 'mayag/include']
mayag_deps = []
if host_machine.system() == 'windows'
  mayag_args += ['-DMAYAG_WITH_WIN32', '-DMAYAG_WITH_D3D12', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX']
  foreach l : ['user32', 'gdi32', 'imm32', 'shell32', 'ole32', 'd2d1', 'dwrite', 'd3d12', 'dxgi', 'd3dcompiler']
    mayag_deps += cxx.find_library(l)
  endforeach
elif host_machine.system() == 'darwin'
  mayag_args += ['-DMAYAG_WITH_COCOA', '-DMAYAG_WITH_METAL']
  mayag_deps += dependency('appleframeworks',
    modules: ['Cocoa', 'CoreFoundation', 'CoreGraphics', 'Metal', 'QuartzCore', 'Foundation', 'Security', 'Network', 'UserNotifications'])
  mayag_deps += cxx.find_library('objc')
else
  # libvulkan is looked for when it starts; without one it draws on the CPU
  mayag_args += ['-DMAYAG_WITH_WAYLAND', '-DMAYAG_WITH_VULKAN']
  mayag_deps += cxx.find_library('dl', required: false)
endif

logo_conf = configuration_data()
logo_conf.set('NEXCHAT_LOGO_SVG', fs.read('../../data/icons/nexchat.svg'))
logo_h = configure_file(input: 'logo_svg.hpp.in', output: 'logo_svg.hpp', configuration: logo_conf)

# the desktop itself is ../next/desktop-*
gui_platform = files('platform/spell_native.cpp')
if host_machine.system() == 'darwin'
  gui_platform += files('app/macmenu.cpp')
endif

nexchat_gui_lib = static_library('nexchat_gui',
  'app/hooks.cpp',
  'app/windows/tools.cpp',
  'app/windows/prefs.cpp',
  'app/windows/pickers.cpp',
  'app/windows/bouncers.cpp',
  'app/app.cpp',
  'app/goto.cpp',
  'app/input.cpp',
  'app/keys.cpp',
  'app/menus.cpp',
  'app/mouse.cpp',
  'app/navigate.cpp',
  'app/tray.cpp',
  'app/viewer.cpp',
  'app/windows/netlist.cpp',
  'widgets/themes.cpp',
  gui_platform,
  logo_h,
  include_directories: include_directories('app', 'app/windows', 'platform', 'widgets'),
  dependencies: [ui_dep] + mayag_deps,
  cpp_pch: 'pch/gui_pch.hpp',
  cpp_args: mayag_args + ['-DNX_UI_GUI', '-DNX_VERSION="' + meson.project_version() + '"'],
  override_options: ['cpp_std=none', 'optimization=' + ui_opt, 'b_ndebug=true'],
)
have_gui = true

# The terminal (`nexchat --tui`): the UI drawn with maya
# (third_party/maya; docs/tui-design.md)
#
#   app/        the program: its model, input, view, and what the core tells it;
#               windows/ has the ones it opens (Preferences, Network List, ...)
#   widgets/    the kit

if tui_opt.disabled() or not fe_core_ok
  subdir_done()
endif
# POSIX only for now
if host_machine.system() == 'windows'
  if tui_opt.enabled()
    error('the TUI does not build on Windows yet')
  endif
  subdir_done()
endif

# maya's drawing half builds with CMake; its jaal host is headers, on our jaal
# (the drawing half reads what platform this is from there too)
maya_opts = cmake.subproject_options()
maya_opts.add_cmake_defines({
  'MAYA_JAAL_DIR': third_party / 'jaal',
  'MAYA_BUILD_APP': false,
  'MAYA_BUILD_EXAMPLES': false,
  'MAYA_BUILD_TESTS': false,
  'MAYA_NATIVE_TUNING': false,    # a portable binary, not -march=native
  'MAYA_CCACHE': false,
  'MAYA_HEAVY_OPT': false,
  'CMAKE_BUILD_TYPE': 'Release',
  'CMAKE_POSITION_INDEPENDENT_CODE': true,
})
# the same language and C++ library as the rest; its warnings are its own
maya_opts.append_compile_args('cpp', fe_cpp_args + '-w', target: 'maya')
maya_proj = cmake.subproject('maya', options: maya_opts)
# Its include dirs by hand: an older meson's cmake module also lists
# third_party/maya/__CMake_build in the source tree, which doesn't exist, and
# -Werror=missing-include-dirs (the C sources get them too) fails on it.
maya_dep = declare_dependency(
  dependencies: maya_proj.dependency('maya').partial_dependency(
    compile_args: true, link_args: true, links: true, sources: true),
  compile_args: '-I' + (third_party / 'maya/include'),
)

tui_cpp_args = fe_cpp_args

tui_widgets = static_library('nexchat_tui_widgets',
  'widgets/rich.cpp',
  'widgets/theme.cpp',
  'widgets/ircfmt.cpp',
  'widgets/chat.cpp',
  'widgets/chantree.cpp',
  'widgets/userlist.cpp',
  'widgets/inputline.cpp',
  'widgets/bars.cpp',
  'widgets/switcher.cpp',
  'widgets/layout.cpp',
  'widgets/menu.cpp',
  'widgets/dialog.cpp',
  'widgets/form.cpp',
  'widgets/panel.cpp',
  'widgets/sheet.cpp',
  'widgets/cmdpopup.cpp',
  cpp_args: tui_cpp_args,
  dependencies: maya_dep,
  override_options: ['cpp_std=none'],
)
tui_widgets_dep = declare_dependency(
  link_with: tui_widgets,
  include_directories: include_directories('widgets'),
  dependencies: maya_dep,
)

tui_widget_tests = executable('tui-widget-tests', 'widgets/tests.cpp',
  cpp_args: tui_cpp_args,
  dependencies: tui_widgets_dep,
  override_options: ['cpp_std=none'],
)
test('tui-widgets', tui_widget_tests, timeout: 30)

# A look at every widget in a real terminal: build/src/fe-maya/tui-gallery
executable('tui-gallery', 'widgets/gallery.cpp',
  cpp_args: tui_cpp_args,
  dependencies: tui_widgets_dep,
  override_options: ['cpp_std=none'],
)

nexchat_tui_lib = static_library('nexchat_tui',
  'app/launch.c',
  'app/windows/netlist.cpp',
  'app/windows/prefs.cpp',
  'app/windows/chanlist.cpp',
  'app/windows/lists.cpp',
  'app/windows/transfers.cpp',
  'app/windows/tools.cpp',
  'app/windows/bouncer.cpp',
  'app/ui.cpp',
  'app/program.cpp',
  'app/view.cpp',
  'app/keys.cpp',
  'app/mouse.cpp',
  'app/menus.cpp',
  'app/palette.cpp',
  'app/cmdpop.cpp',
  'app/find.cpp',
  'app/hooks.cpp',
  include_directories: include_directories('app', 'app/windows'),
  dependencies: [ui_dep, tui_widgets_dep],
  c_args: '-DNX_UI_TUI',
  cpp_args: tui_cpp_args + ['-DNX_UI_TUI', '-DNX_VERSION="' + meson.project_version() + '"'],
  # as the window is: both have jaal's inline functions, and one copy is kept
  override_options: ['cpp_std=none', 'optimization=2', 'b_ndebug=true'],
)
ui_libs += declare_dependency(link_with: nexchat_tui_lib, dependencies: tui_widgets_dep)
ui_defs += '-DHAVE_TUI'

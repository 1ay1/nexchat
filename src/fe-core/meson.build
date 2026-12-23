# What both UIs share. A UI is a jaal program (third_party/jaal): fe-maya
# draws it in the terminal, fe-mayag in a window. Here is everything that
# isn't drawing:
#
#   bridge.h ...   the C ABI between the core and a UI
#   glue/          the core's fe_* calls out to the UI, the UI's nx_core_* in
#   runtime/       GLib's loop as a jaal stream; the start and the end
#   notify/        when to show a desktop notification
#   image/         link previews: fetch and decode
#
# fe_core_dep is compiled into each program (not a library: the core and
# this call each other).

fe_core_ok = false

gui_opt = get_option('gui')
tui_opt = get_option('tui')
if gui_opt.disabled() and tui_opt.disabled()
  subdir_done()
endif
fe_required = gui_opt.enabled() or tui_opt.enabled()
if not add_languages('cpp', native: false, required: fe_required)
  subdir_done()
endif

# ── the compiler ─────────────────────────────────────────────────────────
cxx = meson.get_compiler('cpp')
fe_std = ''
foreach std : ['-std=c++26', '-std=c++2c']
  if fe_std == '' and cxx.has_argument(std)
    fe_std = std
  endif
endforeach
# what jaal needs most of all: structured binding packs (P1061), in GCC 16
# and clang 22; AppleClang doesn't have them
fe_cxx_ok = fe_std != '' and cxx.compiles('''
  #include <expected>
  struct S { int a, b; };
  template <class T> int sum(T t) { auto& [...x] = t; return (x + ...); }
  int main() { return sum(S{1, -1}); }
''', args: fe_std, name: 'C++26 enough for jaal')
if not fe_cxx_ok
  if fe_required
    error('the UIs need a C++26 compiler (GCC 16, clang 22): on macOS, CXX=$(brew --prefix llvm)/bin/clang++')
  endif
  subdir_done()
endif

fs = import('fs')
third_party = meson.project_source_root() / 'third_party'
foreach lib : ['jaal/include/jaal/jaal.hpp', 'maya/CMakeLists.txt', 'mayag/include/mayag/mayag.hpp']
  if not fs.exists(third_party / lib)
    error('missing third_party/' + lib + ': git submodule update --init')
  endif
endforeach

# for every C++ file here and in the UIs
fe_cpp_args = [fe_std]
# Homebrew's clang brings C++ library headers newer than the library macOS
# has, and the program would need symbols that aren't there: use the SDK's
if host_machine.system() == 'darwin' and cxx.get_id() == 'clang'
  sdk = run_command('xcrun', '--sdk', 'macosx', '--show-sdk-path', check: false).stdout().strip()
  if sdk != '' and fs.is_dir(sdk / 'usr/include/c++/v1')
    fe_cpp_args += ['-stdlib++-isystem', sdk / 'usr/include/c++/v1']
  else
    warning('no macOS SDK found: the program may only run on this Mac')
  endif
endif

# ── jaal, the runtime of both ────────────────────────────────────────────
if not find_program('cmake', required: fe_required).found()
  subdir_done()
endif
cmake = import('cmake')
jaal_opts = cmake.subproject_options()
jaal_opts.add_cmake_defines({
  'JAAL_BUILD_TESTS': false,
  'JAAL_BUILD_EXAMPLES': false,
  'JAAL_INSTALL': false,
  'CMAKE_BUILD_TYPE': 'Release',
  'CMAKE_POSITION_INDEPENDENT_CODE': true,
})
# the same language and C++ library as the rest; its warnings are its own
jaal_opts.append_compile_args('cpp', fe_cpp_args + '-w', target: 'jaal')
jaal_proj = cmake.subproject('jaal', options: jaal_opts)
fe_cpp_args += ['-isystem', third_party / 'jaal/include']

# the image decoder: a library, so mayag's include path stays in here
fe_image_lib = static_library('nexchat_image', 'image/decode.cpp',
  cpp_args: fe_cpp_args + ['-isystem', third_party / 'mayag/include'],
  dependencies: libgio_dep,
  override_options: ['cpp_std=none', 'optimization=2'],
)
fe_deps = [dependency('threads'), libgio_dep]
if host_machine.system() == 'darwin'
  fe_deps += dependency('appleframeworks', modules: ['CoreFoundation', 'CoreGraphics', 'ImageIO'])
endif

# one program, two UIs: gen-ui.py says how
ui_headers = files('bridge.h', 'bridge-bnc.h', 'glue/glue.h')
gen_ui = [find_program('python3'), files('gen-ui.py')]
ui_names_h = custom_target('ui-names.h', input: ui_headers, output: 'ui-names.h',
  command: gen_ui + ['names', '@OUTPUT@', '@INPUT@'])
ui_calls_c = custom_target('ui-calls.c', input: ui_headers, output: 'ui-calls.c',
  command: gen_ui + ['calls', '@OUTPUT@', '@INPUT@'])

fe_core_dep = declare_dependency(
  sources: files(
    'glue/fe.c',
    'glue/networks.c',
    'glue/bouncer.c',
    'glue/tools.c',
    'glue/keys.c',
    'glue/cmds.c',
    'glue/lists.c',
    'image/fetch.c',
    'notify/backend.c',
    'notify/plugin-notification.c',
    'runtime/loop.c',
    'runtime/main.c',
  ),
  include_directories: include_directories('.', 'glue', 'runtime'),
  link_with: [jaal_proj.target('jaal'), fe_image_lib],
  dependencies: fe_deps,
)
# what a UI is compiled with: the headers, not the core itself
ui_dep = declare_dependency(
  sources: ui_names_h,
  dependencies: [
    fe_core_dep.partial_dependency(compile_args: true, includes: true),
    hexchat_common_dep.partial_dependency(compile_args: true, includes: true),
  ] + fe_deps,
)
ui_libs = []        # the UIs that are built, for ../nexchat
ui_defs = []
fe_core_ok = true

test('loop-wake', executable('loop-wake', '../../tests/loop-wake.c', 'runtime/loop.c',
  include_directories: [config_h_include, include_directories('runtime')],
  dependencies: libgio_dep,
))

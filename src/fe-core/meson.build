# What both UIs share. A UI is a jaal program (third_party/jaal): fe-maya
# draws it in the terminal, fe-mayag in a window.
#
#   bridge.h ...   the C ABI between the core (../app/shell) and a UI
#   image/         link previews: decoding

gui_opt = get_option('gui')
tui_opt = get_option('tui')
have_gui = false
have_tui = false
if gui_opt.disabled() and tui_opt.disabled()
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
  error('nexchat needs a C++26 compiler (GCC 16, clang 22): on macOS, CXX=$(brew --prefix llvm)/bin/clang++')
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
find_program('cmake')
cmake = import('cmake')
jaal_opts = cmake.subproject_options()
jaal_opts.add_cmake_defines({
  'JAAL_BUILD_TESTS': false,
  'JAAL_BUILD_EXAMPLES': false,
  'JAAL_INSTALL': false,
  'CMAKE_BUILD_TYPE': 'Release',
  'CMAKE_CXX_FLAGS_RELEASE': '-O2 -DNDEBUG',
  'CMAKE_POSITION_INDEPENDENT_CODE': true,
})
# the same language and C++ library as the rest; its warnings are its own
# (and Windows 10 1809's functions: the pseudo console)
jaal_opts.append_compile_args('cpp', fe_cpp_args + '-w'
  + (host_machine.system() == 'windows' ? ['-DNTDDI_VERSION=NTDDI_WIN10_RS5', '-D_WIN32_WINNT=0x0A00'] : []), target: 'jaal')
jaal_opts.set_install(false)
jaal_proj = cmake.subproject('jaal', options: jaal_opts)
fe_cpp_args += ['-isystem', third_party / 'jaal/include']

# the image decoder: a library, so mayag's include path stays in here
fe_image_deps = []
if host_machine.system() == 'darwin'
  fe_image_deps += dependency('appleframeworks', modules: ['CoreFoundation', 'CoreGraphics', 'ImageIO'])
elif host_machine.system() != 'windows'
  fe_image_deps += cxx.find_library('dl', required: false)
endif
fe_image_lib = static_library('nexchat_image', 'image/decode.cpp', 'image/frames.cpp',
  cpp_args: fe_cpp_args + ['-isystem', third_party / 'mayag/include'],
  dependencies: fe_image_deps,
  override_options: ['cpp_std=none', 'optimization=2'],
)
test('image', executable('image-tests', 'image/tests.cpp',
  cpp_args: fe_cpp_args,
  link_with: fe_image_lib,
  dependencies: fe_image_deps,
  override_options: ['cpp_std=none'],
), args: [meson.project_source_root() / 'tests/pictures'], timeout: 60)

# one program, two UIs: gen-ui.py says how
ui_headers = files('bridge.h', 'bridge-bnc.h')
gen_ui = [find_program('python3'), files('gen-ui.py')]
ui_names_h = custom_target('ui-names.h', input: ui_headers, output: 'ui-names.h',
  command: gen_ui + ['names', '@OUTPUT@', '@INPUT@'])
ui_calls_c = custom_target('ui-calls.c', input: ui_headers, output: 'ui-calls.c',
  command: gen_ui + ['calls', '@OUTPUT@', '@INPUT@'])

# what a UI is compiled with: the headers, not the core itself
ui_dep = declare_dependency(
  sources: ui_names_h,
  include_directories: include_directories('.'),
  dependencies: dependency('threads'),
)

project('nexchat', 'c', 'cpp',
  version: '0.7.0',
  license: 'MIT',
  license_files: ['LICENSE', 'THIRD_PARTY_NOTICES.md'],
  meson_version: '>= 1.1.0',
  subproject_dir: 'third_party',
  default_options: ['buildtype=debugoptimized', 'warning_level=1', 'c_std=gnu11', 'b_pie=true'],
)

cc = meson.get_compiler('c')
cxx = meson.get_compiler('cpp')
system = host_machine.system()
plugindir = get_option('libdir') / 'nexchat/plugins'
portable = get_option('portable')
if portable
  add_project_arguments('-DNX_PORTABLE', language: ['c', 'cpp'])
endif

# -Doptimization=s -Ddebug=false, as the packages have it: half the code. What draws
# stays fast. (With --buildtype=release beside it, meson 1.9 forgets the s)
draw_opt = get_option('optimization') == 's' ? '2' : get_option('optimization')
ui_opt = get_option('optimization') == 's' ? 's' : '2'

libssl_dep = dependency('openssl', version: '>= 3.0.0')

# D-Bus for the tray, notifications, --existing and remote scripts; nexchat
# speaks it itself. macOS and Windows have no session bus
use_dbus = get_option('dbus').allowed() and system not in ['windows', 'darwin']
if get_option('dbus').enabled() and not use_dbus
  error('dbus: this system has no session bus')
endif

# Strangers send us text all day. What gets past the code meets a checked
# library, a checked stack and memory that starts as zeros: in our code, the
# libraries built with it, and the plugins. ('plain': the packager decides)
if get_option('buildtype') != 'plain'
  harden = ['-fstack-protector-strong', '-ftrivial-auto-var-init=zero']
  harden_cpp = ['-D_GLIBCXX_ASSERTIONS=1', '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST']
  if system != 'windows'
    harden += ['-fstack-clash-protection', '-fcf-protection=full', '-mbranch-protection=standard']
    if get_option('optimization') not in ['0', 'plain', 'g'] and get_option('b_sanitize') in ['none', []]
      harden += [['-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=3']]
    endif
  endif
  foreach arg : harden
    if cc.has_multi_arguments(arg)
      add_global_arguments(arg, language: ['c', 'cpp'])
    endif
  endforeach
  add_global_arguments(harden_cpp, language: 'cpp')
endif
foreach arg : system == 'windows' ? ['-Wl,--nxcompat', '-Wl,--dynamicbase', '-Wl,--high-entropy-va'] : ['-Wl,-z,relro', '-Wl,-z,now', '-Wl,-z,noexecstack']
  if cc.has_link_argument(arg)
    add_project_link_arguments(arg, language: ['c', 'cpp'])
  endif
endforeach

# what nothing calls isn't in the program
foreach arg : ['-ffunction-sections', '-fdata-sections']
  if cc.has_argument(arg)
    add_global_arguments(arg, language: ['c', 'cpp'])
  endif
endforeach
foreach arg : system == 'darwin' ? ['-Wl,-dead_strip'] : ['-Wl,--gc-sections']
  if cc.has_link_argument(arg)
    add_project_link_arguments(arg, language: ['c', 'cpp'])
  endif
endforeach

if system == 'windows'
  # Windows 10
  add_project_arguments('-D_WIN32_WINNT=0x0A00', '-DNTDDI_VERSION=NTDDI_WIN10', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX',
    language: ['c', 'cpp'])
endif

# the plugins, in C: what is a mistake in every C program is an error here
add_project_arguments(cc.get_supported_arguments('-funsigned-char', '-Wno-unused-parameter',
    '-Werror=implicit-function-declaration', '-Werror=incompatible-pointer-types', '-Werror=int-conversion',
    '-Werror=return-type', '-Werror=format-security'),
  language: 'c')
# {.name = x} says which members are set: the rest are meant to be empty
add_project_arguments(cxx.get_supported_arguments('-Wno-missing-field-initializers', '-Werror=return-type', '-Werror=format-security'),
  language: 'cpp')

subdir('src')
if get_option('plugin')
  subdir('plugins')
endif
subdir('data')
meson.add_install_script('meson_post_install.py')

# macOS: `ninja -C build app` makes build/nexchat.app, with all it needs in it
if system == 'darwin' and have_gui
  run_target('app', depends: nexchat,
    command: [find_program('python3'), files('osx/make-app.py'), meson.current_build_dir()])
endif

summary({
  'The window (mayag)': have_gui,
  'The terminal (maya)': have_tui,
  'D-Bus': use_dbus,
  'Plugins': get_option('plugin'),
  'Lua': get_option('with-lua'),
  'Perl': get_option('with-perl'),
  'Python': get_option('with-python'),
}, bool_yn: true)

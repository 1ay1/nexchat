sysinfo_deps = []

if host_machine.system() == 'windows'
  sysinfo_system = 'windows.c'
  foreach lib : ['advapi32', 'iphlpapi', 'user32', 'winmm']
    sysinfo_deps += cc.find_library(lib)
  endforeach
elif host_machine.system() == 'darwin'
  sysinfo_system = 'mac.c'
  sysinfo_deps += dependency('appleframeworks', modules: ['CoreFoundation', 'IOKit'])
else
  sysinfo_system = 'linux.c'
endif

shared_module('sysinfo', ['sysinfo.c', sysinfo_system],
  include_directories: include_directories('../../src/plugin'),
  dependencies: sysinfo_deps,
  gnu_symbol_visibility: 'hidden',
  install: true,
  install_dir: plugindir,
  name_prefix: '',
  vs_module_defs: 'sysinfo.def',
)

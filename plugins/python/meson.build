python_opt = get_option('with-python')
python_src = files('python.cpp')
if portable
  # built against Python's stable ABI and linked with no Python: any.c finds one,
  # then loads it
  shared_module('python', python_src,
    dependencies: [nx_plugin_dep, dependency(python_opt, version: '>= 3.9').partial_dependency(compile_args: true, includes: true)],
    cpp_args: '-DPy_LIMITED_API=0x03090000',
    override_options: ['cpp_std=c++20'],
    install: true,
    install_dir: plugindir,
    name_prefix: '',
    name_suffix: 'abi3',
  )
  python_src = files('any.c')
  python_dep = []
else
  # -embed is the one that links with libpython
  python_dep = dependency(python_opt.endswith('-embed') ? python_opt : python_opt + '-embed', version: '>= 3.9')
endif

python_plugin = shared_module(portable ? 'python-any' : 'python', python_src,
  dependencies: [nx_plugin_dep, python_dep, cc.find_library('dl', required: false)],
  override_options: ['cpp_std=c++20'],
  install: true,
  install_dir: plugindir,
  name_prefix: '',
)

if have_tui
  test('python-plugin', find_program('sh'),
    args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'python-plugin.py', python_plugin],
    timeout: 180,
  )
endif

python_opt = get_option('with-python')
# -embed is the one that links with libpython
python_dep = dependency(python_opt.endswith('-embed') ? python_opt : python_opt + '-embed', version: '>= 3.9')

python_plugin = shared_module('python', 'python.cpp',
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

if cc.get_id() == 'msvc'
  lua_dep = cc.find_library('lua51')
else
  lua_dep = dependency(get_option('with-lua'))
endif

lua_plugin = shared_module('lua', 'lua.c',
  dependencies: [nx_plugin_dep, lua_dep],
  gnu_symbol_visibility: 'hidden',
  install: true,
  install_dir: plugindir,
  name_prefix: '',
)

if have_tui
  test('lua', find_program('sh'),
    args: [files('../../tests/tui-smoke.sh'), nexchat_tui, 'plugin-lua.py', lua_plugin],
    timeout: 180,
  )
endif

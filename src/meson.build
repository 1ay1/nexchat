# What's in each folder: docs/architecture.md

subdir('fe-core')
if gui_opt.disabled() and tui_opt.disabled()
  warning('no window and no terminal: there is nothing to build but a source tarball')
  subdir_done()
endif
subdir('fe-mayag')
subdir('fe-maya')
if not have_gui and not have_tui
  error('neither the window nor the terminal can be built here')
endif
subdir('irc')
subdir('net')
subdir('client')
subdir('store')
subdir('bouncer')
subdir('dcc')
subdir('dbus')
subdir('keyring')
subdir('app')
subdir('plugin')
subdir('next')

# what desktops and compilers look for once nexchat is installed
if have_gui
  foreach part : ['icons', 'man', 'misc']
    subdir(part)
  endforeach
endif
if get_option('plugin')
  subdir('pkgconfig')
endif

install_data('../LICENSE', '../THIRD_PARTY_NOTICES.md',
  install_dir: get_option('datadir') / 'doc/nexchat')

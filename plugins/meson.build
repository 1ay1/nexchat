plugins = {
  'checksum': get_option('with-checksum'),
  'exec': get_option('with-exec') and system == 'windows',
  'fishlim': get_option('with-fishlim'),
  'lua': get_option('with-lua') != 'false',
  'perl': get_option('with-perl') != 'false',
  'python': get_option('with-python') != 'false',
  'sysinfo': get_option('with-sysinfo'),
  'winamp': get_option('with-winamp') and system == 'windows',
}

foreach name, wanted : plugins
  if wanted
    subdir(name)
  endif
endforeach

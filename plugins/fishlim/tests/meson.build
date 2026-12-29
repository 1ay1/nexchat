fishlim_tests = executable('fishlim_tests',
  ['tests.c', '../dh1080.c', '../fish.c', '../keystore.c', '../utils.c'],
  dependencies: libssl_dep,
  include_directories: include_directories('..'),
)

test('Fishlim Tests', fishlim_tests,
  timeout: 600,
)

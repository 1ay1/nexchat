hexchat_text = executable('nexchat-text',
  sources: [
    'fe-text.c',
  ],
  dependencies: hexchat_common_dep,
  install: true,
)

test('smoke-text', find_program('sh'),
  args: [files('../../tests/smoke-text.sh'), hexchat_text],
  timeout: 60,
)

test('hostile-text', find_program('sh'),
  args: [files('../../tests/hostile-text.sh'), hexchat_text],
  timeout: 60,
)

# a "bouncer" whose network names would add lines to servlist.conf
test('hostile-bouncer', find_program('python3'),
  args: [files('../../tests/hostile-bouncer.py'), hexchat_text],
  timeout: 60,
)

test('connect-fail', find_program('python3'),
  args: [files('../../tests/connect-fail.py'), hexchat_text],
  timeout: 30,
)

test('smart-filter', find_program('sh'),
  args: [files('../../tests/smart-filter.sh'), hexchat_text],
  timeout: 60,
)

test('echo-message', find_program('sh'),
  args: [files('../../tests/echo-message.sh'), hexchat_text],
  timeout: 60,
)

test('batch', find_program('sh'),
  args: [files('../../tests/batch.sh'), hexchat_text],
  timeout: 60,
)

test('cmd-suggest', find_program('sh'),
  args: [files('../../tests/cmd-suggest.sh'), hexchat_text],
  timeout: 30,
)

test('chathistory', find_program('sh'),
  args: [files('../../tests/chathistory.sh'), hexchat_text],
  timeout: 60,
)

# catching up pages through everything missed, not just the first 100
test('chathistory-pages', find_program('sh'),
  args: [files('../../tests/chathistory-pages.sh'), hexchat_text],
  timeout: 60,
)

test('lastlog-logs', find_program('sh'),
  args: [files('../../tests/lastlog-logs.sh'), hexchat_text],
  timeout: 30,
)

test('reply', find_program('sh'),
  args: [files('../../tests/reply.sh'), hexchat_text],
  timeout: 60,
)

test('modern', find_program('sh'),
  args: [files('../../tests/modern.sh'), hexchat_text],
  timeout: 90,
)

# history with joins, modes and reactions in it; "@#chan"
test('playback', find_program('sh'),
  args: [files('../../tests/playback.sh'), hexchat_text],
  timeout: 120,
)

# labeled-response: a command's answer in the tab it was typed in
test('answers', find_program('sh'),
  args: [files('../../tests/answers.sh'), hexchat_text],
  timeout: 90,
)

# draft/metadata-2: display names, avatars, /metadata
test('metadata', find_program('sh'),
  args: [files('../../tests/metadata.sh'), hexchat_text],
  timeout: 60,
)

# the send queue: what's typed doesn't wait for what the program asks
test('sendq', find_program('sh'),
  args: [files('../../tests/sendq.sh'), hexchat_text],
  timeout: 60,
)

# the same against Ergo itself (skipped where it isn't fetched)
test('ergo-live', find_program('sh'),
  args: [files('../../tests/ergo-live.sh'), hexchat_text],
  timeout: 90,
)

test('multiline', find_program('sh'),
  args: [files('../../tests/multiline.sh'), hexchat_text],
  timeout: 90,
)

if libssl_dep.found() and find_program('openssl', required: false).found()
  test('sts', find_program('python3'),
    args: [files('../../tests/sts.py'), hexchat_text],
    timeout: 60,
  )
  if host_machine.system() != 'windows'
    test('net-robust', find_program('python3'),
      args: [files('../../tests/net-robust.py'), hexchat_text],
      timeout: 90,
    )
  endif
endif

test('migrate-config', find_program('sh'),
  args: [files('../../tests/migrate-config.sh'), hexchat_text],
  timeout: 30,
)

# against real soju, ZNC and Ergo (tests/bnc/fetch.sh gets them; skipped without)
test('bouncers', find_program('sh'),
  args: [files('../../tests/bouncers.sh'), hexchat_text],
  timeout: 480,
)
test('bouncers-soju', find_program('sh'),
  args: [files('../../tests/bouncers-soju.sh'), hexchat_text],
  timeout: 480,
)
test('bouncers-search', find_program('sh'),
  args: [files('../../tests/bouncers-search.sh'), hexchat_text],
  timeout: 300,
)

# every setting and every network-list field survives a save and a restart
test('prefs-roundtrip', find_program('python3'),
  args: [files('../../tests/prefs-roundtrip.py'), hexchat_text],
  timeout: 120,
)
test('servlist-roundtrip', find_program('python3'),
  args: [files('../../tests/servlist-roundtrip.py'), hexchat_text],
  timeout: 60,
)
test('redact', find_program('sh'),
  args: [files('../../tests/redact.sh'), hexchat_text],
  timeout: 120,
)
test('mybouncer', find_program('sh'),
  args: [files('../../tests/mybouncer.sh'), hexchat_text],
  timeout: 240,
)
test('typing-chat', find_program('sh'),
  args: [files('../../tests/typing-chat.sh'), hexchat_text],
  timeout: 120,
)

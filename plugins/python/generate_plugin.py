#!/usr/bin/env python3

import sys
import cffi

builder = cffi.FFI()

# hexchat-plugin.h
with open(sys.argv[1]) as f:
    output = []
    eat_until_endif = 0
    # This is very specific to hexchat-plugin.h, it is not a cpp
    for line in f:
        if line.startswith('#define'):
            continue
        elif line.endswith('HEXCHAT_PLUGIN_H\n'):
            continue
        elif 'time.h' in line:
            output.append('typedef int... time_t;')
        elif line.startswith('#if'):
            eat_until_endif += 1
        elif line.startswith('#endif'):
            eat_until_endif -= 1
        elif eat_until_endif and '_hexchat_context' not in line:
            continue
        else:
            output.append(line)
    builder.cdef(''.join(output))

builder.embedding_api('''
extern "Python" int _on_py_command(char **, char **, void *);
extern "Python" int _on_load_command(char **, char **, void *);
extern "Python" int _on_unload_command(char **, char **, void *);
extern "Python" int _on_reload_command(char **, char **, void *);
extern "Python" int _on_say_command(char **, char **, void *);

extern "Python" int _on_command_hook(char **, char **, void *);
extern "Python" int _on_print_hook(char **, void *);
extern "Python" int _on_print_attrs_hook(char **, hexchat_event_attrs *, void *);
extern "Python" int _on_server_hook(char **, char **, void *);
extern "Python" int _on_server_attrs_hook(char **, char **, hexchat_event_attrs *, void *);
extern "Python" int _on_timer_hook(void *);

extern "Python" int _on_plugin_init(char **, char **, char **, char *, char *);
extern "Python" int _on_plugin_deinit(void);

static hexchat_plugin *ph;
''')

builder.set_source('_hexchat_embedded', '''
/* Python's header defines these.. */
#undef HAVE_MEMRCHR
#undef HAVE_STRINGS_H

#include "config.h"
#include "hexchat-plugin.h"

static hexchat_plugin *ph;
CFFI_DLLEXPORT int _on_plugin_init(char **, char **, char **, char *, char *);
CFFI_DLLEXPORT int _on_plugin_deinit(void);

#ifdef WIN32
#include <windows.h>
#include <wchar.h>

/* Python starts at the first call into it, and without its standard library
   it ends the program. The package has that library: libdir is
   <top>/lib/nexchat/plugins, <top> is Python's home. Only while it starts:
   a Python run from here (/exec) has its own. */
static int init_with_home(char **name_out, char **description_out,
                          char **version_out, char *arg)
{
    const char *libdir = hexchat_get_info(ph, "libdirfs");
    wchar_t dir[MAX_PATH * 2], home[MAX_PATH * 2], os_py[MAX_PATH * 2 + 40];
    wchar_t *was = NULL;
    int ret, ours = 0;

    if (MultiByteToWideChar(CP_UTF8, 0, libdir, -1, dir, MAX_PATH * 2 - 10) > 0)
    {
        DWORD len;
        wcscat(dir, L"\\\\..\\\\..\\\\..");
        len = GetFullPathNameW(dir, MAX_PATH * 2, home, NULL);
        if (len > 0 && len < MAX_PATH * 2)
        {
            _snwprintf(os_py, MAX_PATH * 2 + 40, L"%ls\\\\lib\\\\python%d.%d\\\\os.py",
                       home, PY_MAJOR_VERSION, PY_MINOR_VERSION);
            os_py[MAX_PATH * 2 + 39] = 0;
            ours = GetFileAttributesW(os_py) != INVALID_FILE_ATTRIBUTES;
        }
    }
    if (ours)
    {
        const wchar_t *v = _wgetenv(L"PYTHONHOME");
        was = v ? _wcsdup(v) : NULL;
        _wputenv_s(L"PYTHONHOME", home);
    }
    ret = _on_plugin_init(name_out, description_out, version_out, arg, (char *)libdir);
    if (ours)
        _wputenv_s(L"PYTHONHOME", was ? was : L"");
    free(was);
    return ret;
}
#endif

int hexchat_plugin_init(hexchat_plugin *plugin_handle,
                        char **name_out, char **description_out,
                        char **version_out, char *arg)
{
    if (ph != NULL)
    {
        puts ("Python plugin already loaded\\n");
        return 0; /* Prevent loading twice */
    }

    ph = plugin_handle;
#ifdef WIN32
    return init_with_home(name_out, description_out, version_out, arg);
#else
    return _on_plugin_init(name_out, description_out, version_out, arg, HEXCHATLIBDIR);
#endif
}

int hexchat_plugin_deinit(void)
{
    int ret = _on_plugin_deinit();
    ph = NULL;
    return ret;
}
''')

# python.py
with open(sys.argv[2]) as f:
    builder.embedding_init_code(f.read())

# python.c
builder.emit_c_code(sys.argv[3])

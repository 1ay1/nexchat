/* SPDX-License-Identifier: MIT */
/* Python scripts with whichever Python 3 is installed (-Dportable=true): the
 * plugin itself, python.abi3 beside this one, needs libpython in the program
 * before it can be loaded. Without a Python, only who loads a script is told. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hexchat-plugin.h"

#define EXPORT __attribute__((visibility("default")))

typedef int init_fn(hexchat_plugin *, char **, char **, char **, char *);
typedef int deinit_fn(hexchat_plugin *);

static hexchat_plugin *ph;
static void *plugin;

static int open_python(int minor)
{
	char name[64];

	snprintf(name, sizeof name, "libpython3.%d.so.1.0", minor);
	return dlopen(name, RTLD_NOW | RTLD_GLOBAL) != NULL;
}

/* the one `python3` is, else the newest */
static int find_python(void)
{
	char real[PATH_MAX];
	int minor;

	if (realpath("/usr/bin/python3", real)) {
		const char *name = strrchr(real, '/') + 1;

		if (sscanf(name, "python3.%d", &minor) == 1 && minor >= 9 && open_python(minor))
			return 1;
	}
	for (minor = 40; minor >= 9; minor--)
		if (open_python(minor))
			return 1;
	return 0;
}

static void *open_plugin(void)
{
	char path[PATH_MAX];
	Dl_info self;
	char *end;

	if (!dladdr((void *)open_plugin, &self) || !self.dli_fname || strlen(self.dli_fname) >= sizeof path - 16)
		return NULL;
	strcpy(path, self.dli_fname);
	end = strrchr(path, '/');
	strcpy(end ? end + 1 : path, "python.abi3");
	return dlopen(path, RTLD_NOW | RTLD_GLOBAL);
}

static int no_python(char *word[], char *word_eol[], void *script)
{
	const char *end = strrchr(word[2], '.');

	(void)word_eol;
	if (script && (!end || strcasecmp(end, ".py") != 0))
		return HEXCHAT_EAT_NONE;
	hexchat_print(ph, "Python scripts need Python 3.9 or newer, with its library (libpython3 on Debian and Ubuntu): install it and restart nexchat");
	return HEXCHAT_EAT_ALL;
}

EXPORT void hexchat_plugin_get_info(char **name, char **desc, char **version, void **reserved)
{
	(void)reserved;
	*name = "Python";
	*desc = "Python scripting interface";
	*version = "2.0";
}

EXPORT int hexchat_plugin_init(hexchat_plugin *handle, char **name, char **desc, char **version, char *arg)
{
	init_fn *init;

	ph = handle;
	if (!plugin && find_python())
		plugin = open_plugin();
	if (plugin) {
		init = (init_fn *)dlsym(plugin, "hexchat_plugin_init");
		return init ? init(handle, name, desc, version, arg) : 0;
	}
	hexchat_plugin_get_info(name, desc, version, NULL);
	hexchat_hook_command(ph, "LOAD", HEXCHAT_PRI_NORM, no_python, NULL, "script");
	hexchat_hook_command(ph, "PY", HEXCHAT_PRI_NORM, no_python, NULL, NULL);
	return 1;
}

EXPORT int hexchat_plugin_deinit(hexchat_plugin *handle)
{
	deinit_fn *deinit = plugin ? (deinit_fn *)dlsym(plugin, "hexchat_plugin_deinit") : NULL;

	return deinit ? deinit(handle) : 1;
}

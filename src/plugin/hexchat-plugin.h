/* SPDX-License-Identifier: MIT
 *
 * What a plugin is written against: the names, the numbers and the order of
 * hexchat_plugin are the ones plugins made for HexChat were compiled with.
 * New functions only ever go at the end. Copy this file into your plugin.
 *
 *   int  hexchat_plugin_init   (hexchat_plugin *ph, char **name, char **desc, char **version, char *arg);
 *   int  hexchat_plugin_deinit (hexchat_plugin *ph);
 *   void hexchat_plugin_get_info (char **name, char **desc, char **version, void **reserved);
 */
#ifndef HEXCHAT_PLUGIN_H
#define HEXCHAT_PLUGIN_H

#include <time.h>

/* who hears of it first */
#define HEXCHAT_PRI_HIGHEST 127
#define HEXCHAT_PRI_HIGH    64
#define HEXCHAT_PRI_NORM    0
#define HEXCHAT_PRI_LOW     (-64)
#define HEXCHAT_PRI_LOWEST  (-128)

/* hexchat_hook_fd */
#define HEXCHAT_FD_READ      1
#define HEXCHAT_FD_WRITE     2
#define HEXCHAT_FD_EXCEPTION 4
#define HEXCHAT_FD_NOTSOCKET 8

/* what a callback returns */
#define HEXCHAT_EAT_NONE    0 /* go on */
#define HEXCHAT_EAT_HEXCHAT 1 /* the other plugins hear of it, nexchat doesn't */
#define HEXCHAT_EAT_PLUGIN  2 /* nexchat hears of it, the other plugins don't */
#define HEXCHAT_EAT_ALL     (HEXCHAT_EAT_HEXCHAT | HEXCHAT_EAT_PLUGIN)

#ifdef __GNUC__
#define HEXCHAT_PRINTF_(f, a) __attribute__ ((format (printf, f, a)))
#else
#define HEXCHAT_PRINTF_(f, a)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _hexchat_plugin  hexchat_plugin;
typedef struct _hexchat_list    hexchat_list;
typedef struct _hexchat_hook    hexchat_hook;
typedef struct _hexchat_context hexchat_context;

typedef struct
{
	time_t server_time_utc; /* when the server says it was; 0: now */
} hexchat_event_attrs;

/* word[1] is the first word, word_eol[1] all of it; both have 32 */
typedef int (hexchat_word_cb) (char *word[], char *word_eol[], void *data);
typedef int (hexchat_word_attrs_cb) (char *word[], char *word_eol[], hexchat_event_attrs *attrs, void *data);
typedef int (hexchat_print_cb) (char *word[], void *data);
typedef int (hexchat_print_attrs_cb) (char *word[], hexchat_event_attrs *attrs, void *data);
typedef int (hexchat_timer_cb) (void *data);
typedef int (hexchat_fd_cb) (int fd, int flags, void *data);

/* the order plugins were compiled with */
struct _hexchat_plugin
{
	hexchat_hook *(*hexchat_hook_command) (hexchat_plugin *, const char *, int, hexchat_word_cb *, const char *, void *);
	hexchat_hook *(*hexchat_hook_server) (hexchat_plugin *, const char *, int, hexchat_word_cb *, void *);
	hexchat_hook *(*hexchat_hook_print) (hexchat_plugin *, const char *, int, hexchat_print_cb *, void *);
	hexchat_hook *(*hexchat_hook_timer) (hexchat_plugin *, int, hexchat_timer_cb *, void *);
	hexchat_hook *(*hexchat_hook_fd) (hexchat_plugin *, int, int, hexchat_fd_cb *, void *);
	void *(*hexchat_unhook) (hexchat_plugin *, hexchat_hook *);
	void (*hexchat_print) (hexchat_plugin *, const char *);
	void (*hexchat_printf) (hexchat_plugin *, const char *, ...) HEXCHAT_PRINTF_ (2, 3);
	void (*hexchat_command) (hexchat_plugin *, const char *);
	void (*hexchat_commandf) (hexchat_plugin *, const char *, ...) HEXCHAT_PRINTF_ (2, 3);
	int (*hexchat_nickcmp) (hexchat_plugin *, const char *, const char *);
	int (*hexchat_set_context) (hexchat_plugin *, hexchat_context *);
	hexchat_context *(*hexchat_find_context) (hexchat_plugin *, const char *, const char *);
	hexchat_context *(*hexchat_get_context) (hexchat_plugin *);
	const char *(*hexchat_get_info) (hexchat_plugin *, const char *);
	int (*hexchat_get_prefs) (hexchat_plugin *, const char *, const char **, int *);
	hexchat_list *(*hexchat_list_get) (hexchat_plugin *, const char *);
	void (*hexchat_list_free) (hexchat_plugin *, hexchat_list *);
	const char *const *(*hexchat_list_fields) (hexchat_plugin *, const char *);
	int (*hexchat_list_next) (hexchat_plugin *, hexchat_list *);
	const char *(*hexchat_list_str) (hexchat_plugin *, hexchat_list *, const char *);
	int (*hexchat_list_int) (hexchat_plugin *, hexchat_list *, const char *);
	void *(*hexchat_plugingui_add) (hexchat_plugin *, const char *, const char *, const char *, const char *, char *);
	void (*hexchat_plugingui_remove) (hexchat_plugin *, void *);
	int (*hexchat_emit_print) (hexchat_plugin *, const char *, ...);
	int (*hexchat_read_fd) (hexchat_plugin *, void *, char *, int *);
	time_t (*hexchat_list_time) (hexchat_plugin *, hexchat_list *, const char *);
	char *(*hexchat_gettext) (hexchat_plugin *, const char *);
	void (*hexchat_send_modes) (hexchat_plugin *, const char **, int, int, char, char);
	char *(*hexchat_strip) (hexchat_plugin *, const char *, int, int);
	void (*hexchat_free) (hexchat_plugin *, void *);
	int (*hexchat_pluginpref_set_str) (hexchat_plugin *, const char *, const char *);
	int (*hexchat_pluginpref_get_str) (hexchat_plugin *, const char *, char *);
	int (*hexchat_pluginpref_set_int) (hexchat_plugin *, const char *, int);
	int (*hexchat_pluginpref_get_int) (hexchat_plugin *, const char *);
	int (*hexchat_pluginpref_delete) (hexchat_plugin *, const char *);
	int (*hexchat_pluginpref_list) (hexchat_plugin *, char *);
	hexchat_hook *(*hexchat_hook_server_attrs) (hexchat_plugin *, const char *, int, hexchat_word_attrs_cb *, void *);
	hexchat_hook *(*hexchat_hook_print_attrs) (hexchat_plugin *, const char *, int, hexchat_print_attrs_cb *, void *);
	int (*hexchat_emit_print_attrs) (hexchat_plugin *, hexchat_event_attrs *, const char *, ...);
	hexchat_event_attrs *(*hexchat_event_attrs_create) (hexchat_plugin *);
	void (*hexchat_event_attrs_free) (hexchat_plugin *, hexchat_event_attrs *);
};

#if (defined(_WIN32) || defined(__CYGWIN__)) && !defined(NEXCHAT_PLUGIN_HOST)
/* A DLL can't see the program's functions: it calls them through ph. */
#ifndef HEXCHAT_PLUGIN_HANDLE
#define HEXCHAT_PLUGIN_HANDLE (ph)
#endif
#define hexchat_hook_command       ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_command)
#define hexchat_hook_server        ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_server)
#define hexchat_hook_server_attrs  ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_server_attrs)
#define hexchat_hook_print         ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_print)
#define hexchat_hook_print_attrs   ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_print_attrs)
#define hexchat_hook_timer         ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_timer)
#define hexchat_hook_fd            ((HEXCHAT_PLUGIN_HANDLE)->hexchat_hook_fd)
#define hexchat_unhook             ((HEXCHAT_PLUGIN_HANDLE)->hexchat_unhook)
#define hexchat_print              ((HEXCHAT_PLUGIN_HANDLE)->hexchat_print)
#define hexchat_printf             ((HEXCHAT_PLUGIN_HANDLE)->hexchat_printf)
#define hexchat_command            ((HEXCHAT_PLUGIN_HANDLE)->hexchat_command)
#define hexchat_commandf           ((HEXCHAT_PLUGIN_HANDLE)->hexchat_commandf)
#define hexchat_nickcmp            ((HEXCHAT_PLUGIN_HANDLE)->hexchat_nickcmp)
#define hexchat_set_context        ((HEXCHAT_PLUGIN_HANDLE)->hexchat_set_context)
#define hexchat_find_context       ((HEXCHAT_PLUGIN_HANDLE)->hexchat_find_context)
#define hexchat_get_context        ((HEXCHAT_PLUGIN_HANDLE)->hexchat_get_context)
#define hexchat_get_info           ((HEXCHAT_PLUGIN_HANDLE)->hexchat_get_info)
#define hexchat_get_prefs          ((HEXCHAT_PLUGIN_HANDLE)->hexchat_get_prefs)
#define hexchat_list_get           ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_get)
#define hexchat_list_free          ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_free)
#define hexchat_list_fields        ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_fields)
#define hexchat_list_next          ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_next)
#define hexchat_list_str           ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_str)
#define hexchat_list_int           ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_int)
#define hexchat_list_time          ((HEXCHAT_PLUGIN_HANDLE)->hexchat_list_time)
#define hexchat_plugingui_add      ((HEXCHAT_PLUGIN_HANDLE)->hexchat_plugingui_add)
#define hexchat_plugingui_remove   ((HEXCHAT_PLUGIN_HANDLE)->hexchat_plugingui_remove)
#define hexchat_emit_print         ((HEXCHAT_PLUGIN_HANDLE)->hexchat_emit_print)
#define hexchat_emit_print_attrs   ((HEXCHAT_PLUGIN_HANDLE)->hexchat_emit_print_attrs)
#define hexchat_gettext            ((HEXCHAT_PLUGIN_HANDLE)->hexchat_gettext)
#define hexchat_send_modes         ((HEXCHAT_PLUGIN_HANDLE)->hexchat_send_modes)
#define hexchat_strip              ((HEXCHAT_PLUGIN_HANDLE)->hexchat_strip)
#define hexchat_free               ((HEXCHAT_PLUGIN_HANDLE)->hexchat_free)
#define hexchat_pluginpref_set_str ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_set_str)
#define hexchat_pluginpref_get_str ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_get_str)
#define hexchat_pluginpref_set_int ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_set_int)
#define hexchat_pluginpref_get_int ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_get_int)
#define hexchat_pluginpref_delete  ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_delete)
#define hexchat_pluginpref_list    ((HEXCHAT_PLUGIN_HANDLE)->hexchat_pluginpref_list)
#define hexchat_event_attrs_create ((HEXCHAT_PLUGIN_HANDLE)->hexchat_event_attrs_create)
#define hexchat_event_attrs_free   ((HEXCHAT_PLUGIN_HANDLE)->hexchat_event_attrs_free)
#else

/* ── hooks: hear of something, and eat it if you like ── */
/* name "" is what's typed that isn't a command */
hexchat_hook *hexchat_hook_command (hexchat_plugin *ph, const char *name, int priority, hexchat_word_cb *callback, const char *help, void *data);
/* name "PRIVMSG", "433"…, or "RAW LINE" for all of them */
hexchat_hook *hexchat_hook_server (hexchat_plugin *ph, const char *name, int priority, hexchat_word_cb *callback, void *data);
hexchat_hook *hexchat_hook_server_attrs (hexchat_plugin *ph, const char *name, int priority, hexchat_word_attrs_cb *callback, void *data);
/* name as in Settings > Text Events, or "Key Press", "Focus Tab", "Open Context"… */
hexchat_hook *hexchat_hook_print (hexchat_plugin *ph, const char *name, int priority, hexchat_print_cb *callback, void *data);
hexchat_hook *hexchat_hook_print_attrs (hexchat_plugin *ph, const char *name, int priority, hexchat_print_attrs_cb *callback, void *data);
/* every so many ms, until it returns 0 */
hexchat_hook *hexchat_hook_timer (hexchat_plugin *ph, int ms, hexchat_timer_cb *callback, void *data);
hexchat_hook *hexchat_hook_fd (hexchat_plugin *ph, int fd, int flags, hexchat_fd_cb *callback, void *data);
/* returns its data */
void *hexchat_unhook (hexchat_plugin *ph, hexchat_hook *hook);

/* ── doing: in the context (tab) you're in ── */
void hexchat_print (hexchat_plugin *ph, const char *text);
void hexchat_printf (hexchat_plugin *ph, const char *format, ...) HEXCHAT_PRINTF_ (2, 3);
void hexchat_command (hexchat_plugin *ph, const char *command);   /* without its slash */
void hexchat_commandf (hexchat_plugin *ph, const char *format, ...) HEXCHAT_PRINTF_ (2, 3);
/* arguments, then NULL. 1: it was shown (or eaten) */
int hexchat_emit_print (hexchat_plugin *ph, const char *event, ...);
int hexchat_emit_print_attrs (hexchat_plugin *ph, hexchat_event_attrs *attrs, const char *event, ...);
void hexchat_send_modes (hexchat_plugin *ph, const char **nicks, int count, int per_line, char sign, char mode);
hexchat_event_attrs *hexchat_event_attrs_create (hexchat_plugin *ph);
void hexchat_event_attrs_free (hexchat_plugin *ph, hexchat_event_attrs *attrs);

/* ── contexts ── */
int hexchat_set_context (hexchat_plugin *ph, hexchat_context *context);   /* 0: it's gone */
hexchat_context *hexchat_find_context (hexchat_plugin *ph, const char *server, const char *channel);
hexchat_context *hexchat_get_context (hexchat_plugin *ph);

/* ── asking ── */
const char *hexchat_get_info (hexchat_plugin *ph, const char *id);
/* 0: no such setting, 1: string, 2: integer, 3: yes or no (integer) */
int hexchat_get_prefs (hexchat_plugin *ph, const char *name, const char **text, int *number);
int hexchat_nickcmp (hexchat_plugin *ph, const char *a, const char *b);
/* "channels", "dcc", "ignore", "notify", "users" */
hexchat_list *hexchat_list_get (hexchat_plugin *ph, const char *name);
void hexchat_list_free (hexchat_plugin *ph, hexchat_list *list);
/* what a list has: "sname" is a string, 'i' an int, 'p' a pointer, 't' a time */
const char *const *hexchat_list_fields (hexchat_plugin *ph, const char *name);
int hexchat_list_next (hexchat_plugin *ph, hexchat_list *list);      /* once before the first */
const char *hexchat_list_str (hexchat_plugin *ph, hexchat_list *list, const char *name);
int hexchat_list_int (hexchat_plugin *ph, hexchat_list *list, const char *name);
time_t hexchat_list_time (hexchat_plugin *ph, hexchat_list *list, const char *name);
char *hexchat_gettext (hexchat_plugin *ph, const char *text);
/* flags: 1 colours, 2 bold and the like. hexchat_free it */
char *hexchat_strip (hexchat_plugin *ph, const char *text, int len, int flags);
void hexchat_free (hexchat_plugin *ph, void *memory);

/* ── a script engine's scripts, in Window > Plugins and Scripts ── */
void *hexchat_plugingui_add (hexchat_plugin *ph, const char *file, const char *name, const char *about, const char *version, char *reserved);
void hexchat_plugingui_remove (hexchat_plugin *ph, void *handle);

/* ── settings of the plugin's own (addon_<name>.conf); 0: it didn't work ── */
int hexchat_pluginpref_set_str (hexchat_plugin *ph, const char *setting, const char *value);
int hexchat_pluginpref_get_str (hexchat_plugin *ph, const char *setting, char *out);   /* 512 bytes of room */
int hexchat_pluginpref_set_int (hexchat_plugin *ph, const char *setting, int value);
int hexchat_pluginpref_get_int (hexchat_plugin *ph, const char *setting);               /* -1: there's none */
int hexchat_pluginpref_delete (hexchat_plugin *ph, const char *setting);
int hexchat_pluginpref_list (hexchat_plugin *ph, char *out);                       /* "a,b,c", 4096 bytes of room */
#endif

#ifdef __cplusplus
}
#endif
#endif

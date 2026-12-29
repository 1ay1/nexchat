/* SPDX-License-Identifier: MIT
 *
 * Perl scripts. Here is what only C can do: start Perl, and hand it the
 * plugin's functions as HexChat::_*. What scripts see is made of those in
 * lib/HexChat.pm, which is built in (perl-module.h).
 */
#define PERL_NO_GET_CONTEXT
#include <EXTERN.h>
#include <perl.h>
#include <XSUB.h>

#include "hexchat-plugin.h"
#include "perl-module.h"

static hexchat_plugin *ph;
static PerlInterpreter *interpreter;

typedef struct hook
{
	hexchat_hook *hook;
	SV *call;          /* a closure: what it does with its arguments is Perl's */
	int running, dead; /* it may be unhooked by itself */
	struct hook *next;
} hook;
static hook *hooks;

/* ── strings: bytes as they are, marked as UTF-8 if they are that ── */

/* Plain ASCII isn't marked: joined to it, a script's own bytes stay as they are. */
static SV *
from_c (pTHX_ const char *s)
{
	SV *sv;
	const char *c;
	if (!s)
		return newSV (0);
	sv = newSVpv (s, 0);
	for (c = s; *c && !(*c & 0x80); c++)
		;
	if (*c && is_utf8_string ((const U8 *) s, 0))
		SvUTF8_on (sv);
	return sv;
}

static const char *
to_c (pTHX_ SV *sv)
{
	return SvOK (sv) ? SvPV_nolen (sv) : NULL;
}

/* ── hooks ── */

static void
drop (pTHX_ hook *h)
{
	hook **p = &hooks;
	while (*p && *p != h)
		p = &(*p)->next;
	if (*p)
		*p = h->next;
	SvREFCNT_dec (h->call);
	Safefree (h);
}

/* its arguments are on the stack: how many there are doesn't matter here */
static int
call (pTHX_ hook *h, SV **args, int n)
{
	int i, answer = 0;
	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK (SP);
	EXTEND (SP, n);
	for (i = 0; i < n; i++)
		PUSHs (sv_2mortal (args[i]));
	PUTBACK;
	h->running++;
	n = call_sv (h->call, G_SCALAR | G_EVAL);
	h->running--;
	SPAGAIN;
	if (n > 0)
		answer = (int) POPi;
	PUTBACK;
	if (SvTRUE (ERRSV))
	{
		hexchat_print (ph, SvPV_nolen (ERRSV));
		answer = 0;
	}
	FREETMPS;
	LEAVE;
	if (h->dead && !h->running)
	{
		drop (aTHX_ h);
		answer = 0;
	}
	return answer;
}

/* what's there, from the first word on */
static SV *
words (pTHX_ char *word[])
{
	AV *av = newAV ();
	int i, last = 0;
	for (i = 1; i < 32; i++)
		if (word[i] && word[i][0])
			last = i;
	for (i = 1; i <= last; i++)
		av_push (av, from_c (aTHX_ word[i]));
	return newRV_noinc ((SV *) av);
}

static int
on_words (char *word[], char *word_eol[], void *data)
{
	dTHXa (interpreter);
	SV *args[2];
	PERL_SET_CONTEXT (interpreter);
	args[0] = words (aTHX_ word);
	args[1] = words (aTHX_ word_eol);
	return call (aTHX_ data, args, 2);
}

static int
on_print (char *word[], void *data)
{
	dTHXa (interpreter);
	SV *args[1];
	PERL_SET_CONTEXT (interpreter);
	args[0] = words (aTHX_ word);
	return call (aTHX_ data, args, 1);
}

static int
once (pTHX_ hook *h, SV **args, int n)
{
	int again;
	h->running++;                   /* call() mustn't free it: we look at it after */
	again = call (aTHX_ h, args, n);
	h->running--;
	if (h->dead || !again)
	{
		again = 0;
		drop (aTHX_ h);
	}
	return again;
}

static int
on_time (void *data)
{
	dTHXa (interpreter);
	PERL_SET_CONTEXT (interpreter);
	return once (aTHX_ data, NULL, 0);
}

static int
on_fd (int fd, int flags, void *data)
{
	dTHXa (interpreter);
	SV *args[1];
	(void) fd;
	PERL_SET_CONTEXT (interpreter);
	args[0] = newSViv (flags);
	return once (aTHX_ data, args, 1);
}

/* _hook (kind, name or number, priority or flags, call, help) */
XS (XS_hook)
{
	dXSARGS;
	hook *h;
	char kind;
	const char *name;
	int number;
	if (items != 5)
		croak ("hook: five arguments");
	kind = *SvPV_nolen (ST (0));
	name = SvPV_nolen (ST (1));
	number = (int) SvIV (ST (2));
	Newxz (h, 1, hook);
	h->call = newSVsv (ST (3));
	h->next = hooks;
	hooks = h;
	switch (kind)
	{
	case 'c': h->hook = hexchat_hook_command (ph, name, number, on_words, to_c (aTHX_ ST (4)), h); break;
	case 's': h->hook = hexchat_hook_server (ph, name, number, on_words, h); break;
	case 'p': h->hook = hexchat_hook_print (ph, name, number, on_print, h); break;
	case 't': h->hook = hexchat_hook_timer (ph, (int) SvIV (ST (1)), on_time, h); break;
	default:  h->hook = hexchat_hook_fd (ph, (int) SvIV (ST (1)), number, on_fd, h); break;
	}
	XSRETURN_IV (PTR2IV (h));
}

XS (XS_unhook)
{
	dXSARGS;
	hook *h;
	IV wanted = items > 0 ? SvIV (ST (0)) : 0;
	for (h = hooks; h; h = h->next)
		if (PTR2IV (h) == wanted && !h->dead)
			break;
	if (!h)
		XSRETURN_NO;
	hexchat_unhook (ph, h->hook);
	h->dead = 1;
	if (!h->running)
		drop (aTHX_ h);
	XSRETURN_YES;
}

/* ── the rest, each a function of hexchat-plugin.h ── */

XS (XS_print)
{
	dXSARGS;
	if (items > 0 && SvOK (ST (0)))
		hexchat_print (ph, SvPV_nolen (ST (0)));
	XSRETURN_EMPTY;
}

XS (XS_command)
{
	dXSARGS;
	if (items > 0 && SvOK (ST (0)))
	{
		/* running it may come back to Perl, and move the stack */
		char *line = savepv (SvPV_nolen (ST (0)));
		hexchat_command (ph, line);
		Safefree (line);
	}
	XSRETURN_EMPTY;
}

XS (XS_emit)
{
	dXSARGS;
	const char *a[5] = {NULL, NULL, NULL, NULL, NULL};
	int i, did;
	for (i = 1; i < items && i <= 5; i++)
		a[i - 1] = SvOK (ST (i)) ? SvPV_nolen (ST (i)) : "";
	did = items > 0 && hexchat_emit_print (ph, SvPV_nolen (ST (0)), a[0], a[1], a[2], a[3], a[4], NULL);
	XSRETURN_IV (did);
}

XS (XS_find_context)
{
	dXSARGS;
	hexchat_context *c = hexchat_find_context (ph, items > 1 ? to_c (aTHX_ ST (1)) : NULL, items > 0 ? to_c (aTHX_ ST (0)) : NULL);
	if (!c)
		XSRETURN_UNDEF;
	XSRETURN_IV (PTR2IV (c));
}

XS (XS_get_context)
{
	dXSARGS;
	hexchat_context *c = hexchat_get_context (ph);
	PERL_UNUSED_VAR (items);
	if (!c)
		XSRETURN_UNDEF;
	XSRETURN_IV (PTR2IV (c));
}

XS (XS_set_context)
{
	dXSARGS;
	XSRETURN_IV (items > 0 && hexchat_set_context (ph, INT2PTR (hexchat_context *, SvIV (ST (0)))));
}

XS (XS_get_info)
{
	dXSARGS;
	ST (0) = sv_2mortal (from_c (aTHX_ items > 0 && SvOK (ST (0)) ? hexchat_get_info (ph, SvPV_nolen (ST (0))) : NULL));
	XSRETURN (1);
}

XS (XS_get_prefs)
{
	dXSARGS;
	const char *text = NULL;
	int number = 0;
	switch (items > 0 && SvOK (ST (0)) ? hexchat_get_prefs (ph, SvPV_nolen (ST (0)), &text, &number) : 0)
	{
	case 0: XSRETURN_UNDEF;
	case 1: ST (0) = sv_2mortal (from_c (aTHX_ text)); break;
	case 2: ST (0) = sv_2mortal (newSViv (number)); break;
	default: ST (0) = boolSV (number);
	}
	XSRETURN (1);
}

/* a hash for each row; nothing at all if there's no such list */
XS (XS_list)
{
	dXSARGS;
	const char *name = items > 0 ? SvPV_nolen (ST (0)) : "";
	const char *const *fields = hexchat_list_fields (ph, name);
	hexchat_list *list = fields ? hexchat_list_get (ph, name) : NULL;
	AV *rows = newAV ();
	int i;
	if (!list)
	{
		SvREFCNT_dec ((SV *) rows);
		XSRETURN_UNDEF;
	}
	while (hexchat_list_next (ph, list))
	{
		HV *row = newHV ();
		for (i = 0; fields[i]; i++)
		{
			const char *f = fields[i] + 1;
			SV *v = fields[i][0] == 's' ? from_c (aTHX_ hexchat_list_str (ph, list, f))
				: fields[i][0] == 'p' ? newSViv (PTR2IV (hexchat_list_str (ph, list, f)))
				: fields[i][0] == 't' ? newSVnv ((NV) hexchat_list_time (ph, list, f))
				: newSViv (hexchat_list_int (ph, list, f));
			(void) hv_store (row, f, (I32) strlen (f), v, 0);
		}
		av_push (rows, newRV_noinc ((SV *) row));
	}
	hexchat_list_free (ph, list);
	ST (0) = sv_2mortal (newRV_noinc ((SV *) rows));
	XSRETURN (1);
}

XS (XS_nickcmp)
{
	dXSARGS;
	if (items != 2)
		croak_xs_usage (cv, "nick1, nick2");
	XSRETURN_IV (hexchat_nickcmp (ph, SvPV_nolen (ST (0)), SvPV_nolen (ST (1))));
}

XS (XS_strip)
{
	dXSARGS;
	char *plain;
	if (items < 1 || !SvOK (ST (0)))
		XSRETURN_UNDEF;
	plain = hexchat_strip (ph, SvPV_nolen (ST (0)), -1, 3);
	ST (0) = sv_2mortal (from_c (aTHX_ plain));
	hexchat_free (ph, plain);
	XSRETURN (1);
}

/* _send_modes (\@targets, sign, mode, a line) */
XS (XS_send_modes)
{
	dXSARGS;
	AV *av;
	const char **to;
	I32 i, n;
	if (items != 4 || !SvROK (ST (0)) || SvTYPE (SvRV (ST (0))) != SVt_PVAV)
		croak_xs_usage (cv, "\\@targets, sign, mode, modes_per_line");
	av = (AV *) SvRV (ST (0));
	n = (I32) av_len (av) + 1;
	Newxz (to, n + 1, const char *);
	for (i = 0; i < n; i++)
	{
		SV **sv = av_fetch (av, i, 0);
		to[i] = sv ? SvPV_nolen (*sv) : "";
	}
	hexchat_send_modes (ph, to, n, (int) SvIV (ST (3)), *SvPV_nolen (ST (1)), *SvPV_nolen (ST (2)));
	Safefree (to);
	XSRETURN_EMPTY;
}

XS (XS_pref_set)
{
	dXSARGS;
	if (items != 2 || !SvOK (ST (1)))
		XSRETURN_IV (0);
	XSRETURN_IV (hexchat_pluginpref_set_str (ph, SvPV_nolen (ST (0)), SvPV_nolen (ST (1))));
}

XS (XS_pref_get)
{
	dXSARGS;
	char value[512];
	if (items != 1 || !hexchat_pluginpref_get_str (ph, SvPV_nolen (ST (0)), value))
		XSRETURN_UNDEF;
	ST (0) = sv_2mortal (from_c (aTHX_ value));
	XSRETURN (1);
}

XS (XS_pref_delete)
{
	dXSARGS;
	XSRETURN_IV (items == 1 && hexchat_pluginpref_delete (ph, SvPV_nolen (ST (0))));
}

XS (XS_pref_names)
{
	dXSARGS;
	char names[4096] = "";
	PERL_UNUSED_VAR (items);
	hexchat_pluginpref_list (ph, names);
	ST (0) = sv_2mortal (from_c (aTHX_ names));
	XSRETURN (1);
}

/* _listed (file, name, description, version): a line in the window of plugins */
XS (XS_listed)
{
	dXSARGS;
	if (items != 4)
		XSRETURN_UNDEF;
	XSRETURN_IV (PTR2IV (hexchat_plugingui_add (ph, SvPV_nolen (ST (0)), SvPV_nolen (ST (1)), SvPV_nolen (ST (2)), SvPV_nolen (ST (3)), NULL)));
}

XS (XS_unlisted)
{
	dXSARGS;
	if (items == 1 && SvIV (ST (0)))
		hexchat_plugingui_remove (ph, INT2PTR (void *, SvIV (ST (0))));
	XSRETURN_EMPTY;
}

/* ── start and end ── */

EXTERN_C void boot_DynaLoader (pTHX_ CV *cv);

static void
functions (pTHX)
{
	static const struct { const char *name; XSUBADDR_t f; } all[] = {
		{"HexChat::_hook", XS_hook}, {"HexChat::_unhook", XS_unhook}, {"HexChat::_print", XS_print},
		{"HexChat::_command", XS_command}, {"HexChat::_emit", XS_emit}, {"HexChat::_find_context", XS_find_context},
		{"HexChat::get_context", XS_get_context}, {"HexChat::_set_context", XS_set_context}, {"HexChat::_get_info", XS_get_info},
		{"HexChat::get_prefs", XS_get_prefs}, {"HexChat::_list", XS_list}, {"HexChat::nickcmp", XS_nickcmp},
		{"HexChat::_strip", XS_strip}, {"HexChat::_send_modes", XS_send_modes}, {"HexChat::plugin_pref_set", XS_pref_set},
		{"HexChat::plugin_pref_get", XS_pref_get}, {"HexChat::plugin_pref_delete", XS_pref_delete},
		{"HexChat::_pref_names", XS_pref_names}, {"HexChat::_listed", XS_listed}, {"HexChat::_unlisted", XS_unlisted},
	};
	size_t i;
	newXS ("DynaLoader::boot_DynaLoader", boot_DynaLoader, __FILE__);
	for (i = 0; i < sizeof all / sizeof all[0]; i++)
		newXS (all[i].name, all[i].f, __FILE__);
}

/* a sub of ours, with a string or without */
static void
run (pTHX_ const char *sub)
{
	dSP;
	ENTER;
	SAVETMPS;
	PUSHMARK (SP);
	call_pv (sub, G_VOID | G_DISCARD | G_EVAL);
	if (SvTRUE (ERRSV))
		hexchat_print (ph, SvPV_nolen (ERRSV));
	FREETMPS;
	LEAVE;
}

void
hexchat_plugin_get_info (char **name, char **desc, char **version, void **reserved)
{
	*name = "Perl";
	*desc = "Runs scripts written in Perl";
	*version = NX_VERSION;
	if (reserved)
		*reserved = NULL;
}

int
hexchat_plugin_init (hexchat_plugin *handle, char **name, char **desc, char **version, char *arg)
{
	static int prepared;
	static char *argv[] = {"", "-e", "0", NULL};
	(void) arg;
	ph = handle;
	hexchat_plugin_get_info (name, desc, version, NULL);
	if (interpreter)
	{
		hexchat_print (ph, "Perl is loaded already");
		return 0;
	}
	if (!prepared)
	{
		int argc = 3;
		char **args = argv, **env = NULL;
		PERL_SYS_INIT3 (&argc, &args, &env);
		prepared = 1;
	}
	interpreter = perl_alloc ();
	if (!interpreter)
		return 0;
	{
		dTHXa (interpreter);
		PERL_SET_CONTEXT (interpreter);
		perl_construct (interpreter);
		PL_exit_flags |= PERL_EXIT_DESTRUCT_END;
		if (perl_parse (interpreter, functions, 3, argv, NULL) != 0)
		{
			hexchat_print (ph, "Perl didn't start");
			return 0;
		}
		sv_setpv (get_sv ("HexChat::VERSION", GV_ADD), NX_VERSION);
		eval_sv (sv_2mortal (newSVpvn (perl_module, sizeof perl_module - 1)), G_VOID | G_DISCARD | G_EVAL);
		if (SvTRUE (ERRSV))
			hexchat_print (ph, SvPV_nolen (ERRSV));
		run (aTHX_ "HexChat::_start");
	}
	return 1;
}

int
hexchat_plugin_deinit (hexchat_plugin *handle)
{
	(void) handle;
	if (interpreter)
	{
		dTHXa (interpreter);
		PERL_SET_CONTEXT (interpreter);
		run (aTHX_ "HexChat::_end");
		while (hooks)
		{
			hook *h = hooks;
			hexchat_unhook (ph, h->hook);
			drop (aTHX_ h);
		}
		PL_perl_destruct_level = 1;
		perl_destruct (interpreter);
		perl_free (interpreter);
		interpreter = NULL;
	}
	return 1;
}

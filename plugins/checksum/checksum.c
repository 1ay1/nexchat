/* HexChat
 * Copyright (c) 2010-2012 Berke Viktor.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/evp.h>

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#define EXPORT /* checksum.def */
#else
#include <pthread.h>
#define EXPORT __attribute__ ((visibility ("default")))
#endif

#include "hexchat-plugin.h"

static hexchat_plugin *ph;									/* plugin handle */
static char name[] = "Checksum";
static char desc[] = "Calculate checksum for DCC file transfers";
static char version[] = "4.0";

/* A file being summed in a thread. Only `done` is shared while it runs: a timer
 * looks at it, because the plugin's functions are for the program's thread. */
typedef struct Job {
	struct Job *next;
	bool send_message;
	char *servername;
	char *channel;
	char *filename;
	char checksum[2 * EVP_MAX_MD_SIZE + 1];
	int error;									/* an errno */
#ifdef _WIN32
	HANDLE thread;
#else
	pthread_t thread;
#endif
	int done, stop;
} Job;

#ifdef _WIN32
#define get_flag(f) InterlockedCompareExchange ((volatile LONG *) (f), 0, 0)
#define set_flag(f) InterlockedExchange ((volatile LONG *) (f), 1)
#else
#define get_flag(f) __atomic_load_n (f, __ATOMIC_ACQUIRE)
#define set_flag(f) __atomic_store_n (f, 1, __ATOMIC_RELEASE)
#endif

static Job *jobs;
static hexchat_hook *timer;

static char *
copy (const char *str)
{
	size_t len = str ? strlen (str) + 1 : 0;
	char *out = str ? malloc (len) : NULL;

	return out ? memcpy (out, str, len) : NULL;
}

static FILE *
open_file (const char *filename)
{
#ifdef _WIN32
	wchar_t wide[4096];

	if (!MultiByteToWideChar (CP_UTF8, 0, filename, -1, wide, 4096))
	{
		errno = ENAMETOOLONG;
		return NULL;
	}
	return _wfopen (wide, L"rb");
#else
	return fopen (filename, "rbe");
#endif
}

static void
sha256_file (Job *job)
{
	unsigned char buffer[32768], hash[EVP_MAX_MD_SIZE];
	unsigned int i, hash_len = 0;
	size_t len;
	EVP_MD_CTX *ctx;
	FILE *file = open_file (job->filename);

	if (!file)
	{
		job->error = errno;
		return;
	}

	ctx = EVP_MD_CTX_new ();
	if (!ctx || !EVP_DigestInit_ex (ctx, EVP_sha256 (), NULL))
		job->error = ENOMEM;

	errno = 0;
	while (!job->error && !get_flag (&job->stop) && (len = fread (buffer, 1, sizeof (buffer), file)) > 0)
		EVP_DigestUpdate (ctx, buffer, len);
	if (!job->error && ferror (file))
		job->error = errno ? errno : EIO;

	if (!job->error && EVP_DigestFinal_ex (ctx, hash, &hash_len))
	{
		for (i = 0; i < hash_len; i++)
			sprintf (job->checksum + 2 * i, "%02x", hash[i]);
	}

	EVP_MD_CTX_free (ctx);
	fclose (file);
}

#ifdef _WIN32
static unsigned __stdcall
#else
static void *
#endif
run_job (void *job)
{
	sha256_file (job);
	set_flag (&((Job *) job)->done);
	return 0;
}

static void
print_sha256_result (Job *info)
{
	// So then we get the next best available channel, since we always want to print at least somewhere, it's fine
	hexchat_context *ctx = hexchat_find_context(ph, info->servername, info->channel);
	if (!ctx) {
		// before we print a private message to the wrong channel, we exit early
		if (info->send_message) {
			return;
		}

		// if the context isn't found the first time, we search in the server
		ctx = hexchat_find_context(ph, info->servername, NULL);
		if (!ctx) {
			// The second time we exit early, since printing in another server isn't desireable
			return;
		}
	}

	hexchat_set_context(ph, ctx);

	if (info->error) {
		hexchat_printf (ph, "Failed to create checksum for %s: %s\n", info->filename, strerror (info->error));
	} else if (info->send_message) {
		hexchat_commandf (ph, "quote PRIVMSG %s :SHA-256 checksum for %s (remote): %s", hexchat_get_info (ph, "channel"), info->filename, info->checksum);
	} else {
		hexchat_printf (ph, "SHA-256 checksum for %s (local): %s\n", info->filename, info->checksum);
	}
}

static void
free_job (Job *job)
{
	free (job->servername);
	free (job->channel);
	free (job->filename);
	free (job);
}

/* Waits for its thread, which is over or about to be */
static void
end_job (Job *job)
{
#ifdef _WIN32
	WaitForSingleObject (job->thread, INFINITE);
	CloseHandle (job->thread);
#else
	pthread_join (job->thread, NULL);
#endif
	free_job (job);
}

static int
check_jobs (void *userdata)
{
	hexchat_context *before = hexchat_get_context (ph);
	Job **link = &jobs;

	while (*link)
	{
		Job *job = *link;

		if (!get_flag (&job->done))
		{
			link = &job->next;
			continue;
		}
		*link = job->next;
		print_sha256_result (job);
		end_job (job);
	}
	hexchat_set_context (ph, before);

	if (!jobs)
		timer = NULL;
	return jobs != NULL;
}

/* Takes filename */
static void
start_job (char *filename, bool send_message)
{
	Job *job = calloc (1, sizeof (Job));
	bool started;

	if (!job || !filename)
	{
		free (job);
		free (filename);
		return;
	}
	job->filename = filename;
	job->servername = copy (hexchat_get_info (ph, "server"));
	job->channel = copy (hexchat_get_info (ph, "channel"));
	job->send_message = send_message;

#ifdef _WIN32
	job->thread = (HANDLE) _beginthreadex (NULL, 0, run_job, job, 0, NULL);
	started = job->thread != NULL;
#else
	started = pthread_create (&job->thread, NULL, run_job, job) == 0;
#endif
	if (!started)
	{
		job->error = EAGAIN;
		print_sha256_result (job);
		free_job (job);
		return;
	}

	job->next = jobs;
	jobs = job;
	if (!timer)
		timer = hexchat_hook_timer (ph, 100, check_jobs, NULL);
}

static int
dccrecv_cb (char *word[], void *userdata)
{
	const char *dir;
	char *filename;
	size_t size;

	if (hexchat_get_prefs (ph, "dcc_completed_dir", &dir, NULL) == 1 && dir[0] != '\0')
	{
		size = strlen (dir) + strlen (word[1]) + 2;
		filename = malloc (size);
		if (filename)
			snprintf (filename, size, "%s%s%s", dir, strchr ("/\\", dir[strlen (dir) - 1]) ? "" : "/", word[1]);
	}
	else
		filename = copy (word[2]);

	start_job (filename, false);
	return HEXCHAT_EAT_NONE;
}

static int
dccoffer_cb (char *word[], void *userdata)
{
	start_job (copy (word[3]), true);
	return HEXCHAT_EAT_NONE;
}

EXPORT int
hexchat_plugin_init (hexchat_plugin *plugin_handle, char **plugin_name, char **plugin_desc, char **plugin_version, char *arg)
{
	ph = plugin_handle;

	*plugin_name = name;
	*plugin_desc = desc;
	*plugin_version = version;

	hexchat_hook_print (ph, "DCC RECV Complete", HEXCHAT_PRI_NORM, dccrecv_cb, NULL);
	hexchat_hook_print (ph, "DCC Offer", HEXCHAT_PRI_NORM, dccoffer_cb, NULL);

	hexchat_printf (ph, "%s plugin loaded\n", name);
	return 1;
}

EXPORT int
hexchat_plugin_deinit (void)
{
	/* a thread mustn't outlive the code it runs */
	while (jobs)
	{
		Job *job = jobs;

		jobs = job->next;
		set_flag (&job->stop);
		end_job (job);
	}
	timer = NULL;

	hexchat_printf (ph, "%s plugin unloaded\n", name);
	return 1;
}

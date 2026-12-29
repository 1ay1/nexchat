/* SPDX-License-Identifier: MIT */
#ifndef SYSINFO_H
#define SYSINFO_H

#include <stddef.h>

#define INFO_SIZE 400

/* What each system's file has: puts text in out, or returns 0 if there's none. */
int sysinfo_os (char *out);
int sysinfo_cpu (char *out);
int sysinfo_memory (char *out);
int sysinfo_storage (char *out);
int sysinfo_vga (char *out);
int sysinfo_sound (char *out);
int sysinfo_ethernet (char *out);
int sysinfo_uptime (char *out);

/* For them, in sysinfo.c. All write at most INFO_SIZE. */
void add_text (char *out, const char *separator, const char *text);
int put_cpu (char *out, const char *model, double mhz);
int put_memory (char *out, double total, double available, double swap_total, double swap_free);
int put_storage (char *out, double total, double available);
int put_uptime (char *out, long long seconds);

#endif

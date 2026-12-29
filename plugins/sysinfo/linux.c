/* SPDX-License-Identifier: MIT
 *
 * From /proc, /sys, os-release and the pci.ids file, where there is one.
 */

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>

#include "sysinfo.h"

/* The first line of a file, without its newline */
static int
read_line (const char *path, char *line, int size)
{
	FILE *file = fopen (path, "re");
	int ok = file && fgets (line, size, file);

	if (file)
		fclose (file);
	if (ok)
		line[strcspn (line, "\n")] = 0;
	return ok;
}

/* What follows "name", blanks and the separator in the first line that starts so */
static int
read_value (const char *path, const char *name, char separator, char *value, int size)
{
	char line[1024], *p;
	size_t len = strlen (name);
	FILE *file = fopen (path, "re");
	int ok = 0;

	while (file && !ok && fgets (line, sizeof (line), file))
	{
		if (strncmp (line, name, len))
			continue;
		p = line + len + strspn (line + len, " \t");
		if (*p != separator)
			continue;
		p += 1 + strspn (p + 1, " \t");
		p[strcspn (p, "\n")] = 0;
		snprintf (value, size, "%s", p);
		ok = 1;
	}
	if (file)
		fclose (file);
	return ok;
}

int
sysinfo_os (char *out)
{
	char value[256], *in = value, *to = value;
	struct utsname un;

	if (!read_value ("/etc/os-release", "PRETTY_NAME", '=', value, sizeof (value))
		&& !read_value ("/usr/lib/os-release", "PRETTY_NAME", '=', value, sizeof (value)))
	{
		if (uname (&un) < 0)
			return 0;
		snprintf (out, INFO_SIZE, "%s %s", un.sysname, un.release);
		return 1;
	}

	/* it's quoted as in a shell */
	for (; *in; in++)
	{
		if (*in == '\\' && in[1])
			*to++ = *++in;
		else if (*in != '"' && *in != '\'')
			*to++ = *in;
	}
	*to = 0;
	snprintf (out, INFO_SIZE, "%s", value);
	return *value != 0;
}

int
sysinfo_cpu (char *out)
{
	char model[256], mhz[64];
	struct utsname un;

	/* ARM has no model name: the board's, or at least the architecture */
	if (!read_value ("/proc/cpuinfo", "model name", ':', model, sizeof (model))
		&& !read_line ("/proc/device-tree/model", model, sizeof (model)))
	{
		if (uname (&un) < 0)
			return 0;
		snprintf (model, sizeof (model), "%s", un.machine);
	}

	/* what it can do, not how fast it happens to be now */
	if (read_line ("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", mhz, sizeof (mhz)))
		return put_cpu (out, model, atof (mhz) / 1000);
	if (read_value ("/proc/cpuinfo", "cpu MHz", ':', mhz, sizeof (mhz)))
		return put_cpu (out, model, atof (mhz));
	return put_cpu (out, model, 0);
}

static double
meminfo (const char *name)
{
	char value[64];

	return read_value ("/proc/meminfo", name, ':', value, sizeof (value)) ? atof (value) * 1024 : 0;
}

int
sysinfo_memory (char *out)
{
	double available = meminfo ("MemAvailable");

	return put_memory (out, meminfo ("MemTotal"), available ? available : meminfo ("MemFree"),
		meminfo ("SwapTotal"), meminfo ("SwapFree"));
}

int
sysinfo_storage (char *out)
{
	char line[4096], device[1024], dir[2048], *seen = calloc (1, 1), *more, *in, *to;
	double total = 0, available = 0;
	struct statvfs fs;
	FILE *file = fopen ("/proc/self/mounts", "re");

	while (seen && file && fgets (line, sizeof (line), file))
	{
		if (sscanf (line, "%1022s %2047s", device, dir) != 2
			|| strncmp (device, "/dev/", 5) || !strncmp (device, "/dev/loop", 9) || !strcmp (device, "/dev/fuse"))
			continue;

		/* one disk is often mounted in many places (btrfs, bind mounts): count it once */
		strcat (device, "\n");
		if (strstr (seen, device))
			continue;

		/* a space in the name is \040 */
		for (in = to = dir; *in; in++)
		{
			if (*in == '\\' && strspn (in + 1, "01234567") >= 3)
			{
				*to++ = (in[1] - '0') << 6 | (in[2] - '0') << 3 | (in[3] - '0');
				in += 3;
			}
			else
				*to++ = *in;
		}
		*to = 0;
		if (statvfs (dir, &fs) < 0)
			continue;

		total += (double) fs.f_blocks * fs.f_frsize;
		available += (double) fs.f_bavail * fs.f_frsize;
		more = realloc (seen, strlen (seen) + strlen (device) + 1);
		if (!more)
			break;
		seen = more;
		strcat (seen, device);
	}
	if (file)
		fclose (file);
	free (seen);

	/* ZFS, a container: no device to see */
	if (!total && statvfs ("/", &fs) == 0)
	{
		total = (double) fs.f_blocks * fs.f_frsize;
		available = (double) fs.f_bavail * fs.f_frsize;
	}
	return put_storage (out, total, available);
}

/* "Vendor Device", or the numbers when pci.ids doesn't know them. The file has
 * "10de  NVIDIA Corporation" and under it, after a tab, "2882  AD107". */
static void
pci_name (unsigned vendor, unsigned device, char *name, size_t size)
{
	static const char *const paths[] = {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids", "/usr/share/pci.ids"};
	char line[512], id[8];
	FILE *file = NULL;
	size_t i;
	int in_vendor = 0;

	snprintf (name, size, "%04x:%04x", vendor, device);
	for (i = 0; i < 3 && !file; i++)
		file = fopen (paths[i], "re");
	if (!file)
		return;

	while (fgets (line, sizeof (line), file))
	{
		line[strcspn (line, "\n")] = 0;
		if (!in_vendor)
		{
			snprintf (id, sizeof (id), "%04x  ", vendor);
			if (strncmp (line, id, 6))
				continue;
			in_vendor = 1;
			snprintf (name, size, "%.200s %04x", line + 6, device);
			snprintf (id, sizeof (id), "\t%04x  ", device);
		}
		else if (!strncmp (line, id, 7))
		{
			/* what's there is "Vendor 2882": the name goes over the number */
			i = strlen (name) - 4;
			snprintf (name + i, size - i, "%.*s", (int) (size - i - 1), line + 7);
			break;
		}
		else if (*line && *line != '\t' && *line != '#')
			break;
	}
	fclose (file);
}

static unsigned
pci_number (const char *device, const char *what)
{
	char path[512], value[32];

	snprintf (path, sizeof (path), "/sys/bus/pci/devices/%s/%s", device, what);
	return read_line (path, value, sizeof (value)) ? strtoul (value, NULL, 16) : 0;
}

/* The devices whose class, shifted, is this one */
static int
pci_devices (char *out, unsigned class, int shift)
{
	DIR *dir = opendir ("/sys/bus/pci/devices");
	struct dirent *entry;
	char name[256];

	*out = 0;
	while (dir && (entry = readdir (dir)))
	{
		if (*entry->d_name == '.' || pci_number (entry->d_name, "class") >> shift != class)
			continue;
		pci_name (pci_number (entry->d_name, "vendor"), pci_number (entry->d_name, "device"), name, sizeof (name));
		add_text (out, ", ", name);
	}
	if (dir)
		closedir (dir);
	return *out != 0;
}

int
sysinfo_vga (char *out)
{
	return pci_devices (out, 0x03, 16);
}

int
sysinfo_ethernet (char *out)
{
	return pci_devices (out, 0x0200, 8);
}

/* " 0 [PCH            ]: HDA-Intel - HDA Intel PCH", then a line of details */
int
sysinfo_sound (char *out)
{
	char line[512], *name;
	FILE *file = fopen ("/proc/asound/cards", "re");

	*out = 0;
	while (file && fgets (line, sizeof (line), file))
	{
		name = strstr (line, "]: ");
		if (!name)
			continue;
		name[strcspn (name, "\n")] = 0;
		add_text (out, ", ", name + 3);
	}
	if (file)
		fclose (file);
	return *out != 0;
}

int
sysinfo_uptime (char *out)
{
	char line[64];

	return read_line ("/proc/uptime", line, sizeof (line)) && put_uptime (out, atoll (line));
}

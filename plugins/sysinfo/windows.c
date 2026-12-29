/* SPDX-License-Identifier: MIT
 *
 * From the registry and the Win32 API.
 */

#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sysinfo.h"

static void
add_wide (char *out, const wchar_t *text)
{
	char utf8[INFO_SIZE];

	/* two screens on one card are two devices with one name */
	if (WideCharToMultiByte (CP_UTF8, 0, text, -1, utf8, sizeof (utf8), NULL, NULL) && *utf8 && !strstr (out, utf8))
		add_text (out, ", ", utf8);
}

static int
registry (const wchar_t *key, const wchar_t *name, char *out)
{
	wchar_t value[256];
	DWORD size = sizeof (value);

	*out = 0;
	if (RegGetValueW (HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, NULL, value, &size) == ERROR_SUCCESS)
		add_wide (out, value);
	return *out != 0;
}

int
sysinfo_os (char *out)
{
	static const wchar_t key[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
	char build[INFO_SIZE], version[INFO_SIZE];

	if (!registry (key, L"ProductName", out))
		return 0;
	/* Windows 11 still says it's 10 there */
	if (registry (key, L"CurrentBuildNumber", build) && atoi (build) >= 22000 && !strncmp (out, "Windows 10", 10))
		out[9] = '1';
	if (registry (key, L"DisplayVersion", version))
		add_text (out, " ", version);
	return 1;
}

int
sysinfo_cpu (char *out)
{
	static const wchar_t key[] = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
	char model[INFO_SIZE];
	DWORD mhz = 0, size = sizeof (mhz);
	size_t len;

	if (!registry (key, L"ProcessorNameString", model))
		return 0;
	for (len = strlen (model); len && model[len - 1] == ' '; len--)
		model[len - 1] = 0;
	RegGetValueW (HKEY_LOCAL_MACHINE, key, L"~MHz", RRF_RT_REG_DWORD, NULL, &mhz, &size);
	return put_cpu (out, model, mhz);
}

int
sysinfo_memory (char *out)
{
	MEMORYSTATUSEX mem;
	double swap, swap_free;

	mem.dwLength = sizeof (mem);
	if (!GlobalMemoryStatusEx (&mem))
		return 0;
	/* its "page file" is the memory and the page file */
	swap = (double) mem.ullTotalPageFile - (double) mem.ullTotalPhys;
	swap_free = (double) mem.ullAvailPageFile - (double) mem.ullAvailPhys;
	return put_memory (out, (double) mem.ullTotalPhys, (double) mem.ullAvailPhys, swap,
		swap_free < 0 ? 0 : swap_free > swap ? swap : swap_free);
}

int
sysinfo_storage (char *out)
{
	wchar_t drives[512], *drive;
	double total = 0, available = 0;
	DWORD len = GetLogicalDriveStringsW (511, drives);

	if (!len || len > 511)
		return 0;
	for (drive = drives; *drive; drive += wcslen (drive) + 1)
	{
		ULARGE_INTEGER left, all;

		if (GetDriveTypeW (drive) == DRIVE_FIXED && GetDiskFreeSpaceExW (drive, &left, &all, NULL))
		{
			total += (double) all.QuadPart;
			available += (double) left.QuadPart;
		}
	}
	return put_storage (out, total, available);
}

int
sysinfo_vga (char *out)
{
	DISPLAY_DEVICEW device;
	DWORD i;

	*out = 0;
	device.cb = sizeof (device);
	for (i = 0; EnumDisplayDevicesW (NULL, i, &device, 0); i++)
	{
		if (device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
			add_wide (out, device.DeviceString);
	}
	return *out != 0;
}

int
sysinfo_sound (char *out)
{
	WAVEOUTCAPSW caps;
	UINT i, count = waveOutGetNumDevs ();

	*out = 0;
	for (i = 0; i < count; i++)
	{
		if (waveOutGetDevCapsW (i, &caps, sizeof (caps)) == MMSYSERR_NOERROR)
			add_wide (out, caps.szPname);
	}
	return *out != 0;
}

int
sysinfo_ethernet (char *out)
{
	ULONG size = 64 * 1024;
	IP_ADAPTER_ADDRESSES *all = malloc (size), *one;

	*out = 0;
	if (all && GetAdaptersAddresses (AF_UNSPEC, 0, NULL, all, &size) == NO_ERROR)
	{
		for (one = all; one; one = one->Next)
		{
			if (one->IfType == IF_TYPE_ETHERNET_CSMACD)
				add_wide (out, one->Description);
		}
	}
	free (all);
	return *out != 0;
}

int
sysinfo_uptime (char *out)
{
	return put_uptime (out, GetTickCount64 () / 1000);
}

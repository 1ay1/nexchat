/* SPDX-License-Identifier: MIT
 *
 * From sysctl, and IOKit for the graphics card.
 */

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/sysctl.h>
#include <sys/time.h>

#include "sysinfo.h"

static int
get (const char *name, void *value, size_t size)
{
	memset (value, 0, size);
	return sysctlbyname (name, value, &size, NULL, 0) == 0;
}

int
sysinfo_os (char *out)
{
	char version[64];

	if (!get ("kern.osproductversion", version, sizeof (version)))
		return 0;
	snprintf (out, INFO_SIZE, "macOS %s", version);
	return 1;
}

int
sysinfo_cpu (char *out)
{
	char model[256];
	uint64_t hz;

	if (!get ("machdep.cpu.brand_string", model, sizeof (model)))
		return 0;
	/* Apple's own chips don't say */
	return put_cpu (out, model, get ("hw.cpufrequency_max", &hz, sizeof (hz)) ? hz / 1e6 : 0);
}

int
sysinfo_memory (char *out)
{
	uint64_t total;
	struct xsw_usage swap;
	vm_statistics64_data_t vm;
	mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;

	if (!get ("hw.memsize", &total, sizeof (total))
		|| host_statistics64 (mach_host_self (), HOST_VM_INFO64, (host_info64_t) &vm, &count) != KERN_SUCCESS)
		return 0;
	get ("vm.swapusage", &swap, sizeof (swap));
	return put_memory (out, total, ((double) vm.free_count + vm.inactive_count) * vm_kernel_page_size,
		swap.xsu_total, swap.xsu_avail);
}

int
sysinfo_storage (char *out)
{
	struct statfs fs;

	/* the volumes of a disk share its space: one stands for all */
	return statfs ("/", &fs) == 0
		&& put_storage (out, (double) fs.f_blocks * fs.f_bsize, (double) fs.f_bavail * fs.f_bsize);
}

int
sysinfo_vga (char *out)
{
	io_iterator_t found;
	io_object_t card;
	char name[256];

	*out = 0;
	if (IOServiceGetMatchingServices (MACH_PORT_NULL, IOServiceMatching ("IOAccelerator"), &found) != KERN_SUCCESS)
		return 0;
	while ((card = IOIteratorNext (found)))
	{
		/* its own, or that of the PCI device it's on: a string, or the bytes of one */
		CFTypeRef model = IORegistryEntrySearchCFProperty (card, kIOServicePlane, CFSTR ("model"), NULL,
			kIORegistryIterateRecursively | kIORegistryIterateParents);

		memset (name, 0, sizeof (name));
		if (model && CFGetTypeID (model) == CFStringGetTypeID ())
			CFStringGetCString (model, name, sizeof (name), kCFStringEncodingUTF8);
		else if (model && CFGetTypeID (model) == CFDataGetTypeID ())
			CFDataGetBytes (model, CFRangeMake (0, MIN (CFDataGetLength (model), (CFIndex) sizeof (name) - 1)), (UInt8 *) name);
		if (*name)
			add_text (out, ", ", name);
		if (model)
			CFRelease (model);
		IOObjectRelease (card);
	}
	IOObjectRelease (found);
	return *out != 0;
}

int
sysinfo_sound (char *out)
{
	return 0;
}

int
sysinfo_ethernet (char *out)
{
	return 0;
}

int
sysinfo_uptime (char *out)
{
	struct timeval boot;

	return get ("kern.boottime", &boot, sizeof (boot)) && put_uptime (out, time (NULL) - boot.tv_sec);
}

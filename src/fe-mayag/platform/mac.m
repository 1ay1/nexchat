// SPDX-License-Identifier: MIT
/* mac.m: what the system tells a Mac app, beyond its windows: links
   opened with it, the Dock icon, sleep, the network, the screen's lock; and
   what it does for one: the menu bar and the file panels.
   mayag owns the application and its delegate; the one method it hasn't
   (openURLs) is added to it here. */

#import <AppKit/AppKit.h>
#import <Network/Network.h>
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include "mac.h"
#include "tray.h"

static NSString *
str (const char *s)
{
	NSString *n = s ? [NSString stringWithUTF8String:s] : nil;
	return n ? n : @"";		/* nil: not UTF-8 */
}

/* -application:openURLs: irc://, ircs:// from a browser or `open` */
static void
open_urls (id self, SEL _cmd, NSApplication *app, NSArray<NSURL *> *urls)
{
	for (NSURL *u in urls)
		if ([u absoluteString])
			nx_mac_open_url ([[u absoluteString] UTF8String]);
}

/* ── the window, and what brings it back ───────────────────────────── */

static NSWindow *main_window;		/* the first of ours; the others are its children */
static NSMenu *status_menu (void);

int nx_window_can_hide (void) { return main_window != nil; }
int nx_window_hidden (void) { return main_window && ![main_window isVisible] && ![main_window isMiniaturized]; }

void
nx_window_show (int show)
{
	if (!show)
	{
		/* a full screen of nothing would stay behind */
		if ([main_window styleMask] & NSWindowStyleMaskFullScreen)
			[main_window toggleFullScreen:nil];
		else
			[main_window orderOut:nil];
		return;
	}
	[NSApp activateIgnoringOtherApps:YES];
	if ([main_window isMiniaturized])
		[main_window deminiaturize:nil];
	[main_window makeKeyAndOrderFront:nil];
}

/* the Dock icon clicked (or `open` again) with no window up */
static BOOL
reopen (id self, SEL _cmd, NSApplication *app, BOOL visible)
{
	if (nx_window_hidden () || !visible)
		nx_window_show (1);
	return NO;
}

/* what the menu bar icon has, on the Dock icon's menu too (the system adds Quit) */
static NSMenu *
dock_menu (id self, SEL _cmd, NSApplication *app)
{
	NSMenu *m = status_menu ();
	NSInteger n = [m numberOfItems];

	if (n > 2)
	{
		[m removeItemAtIndex:n - 1];
		[m removeItemAtIndex:n - 2];
	}
	return m;
}

/* ⌘Q, the Dock's Quit, logging out: not the window's close, which may only hide it */
static NSUInteger
should_quit (id self, SEL _cmd, NSApplication *app)
{
	nx_mac_quit ();
	return NSTerminateCancel;	/* we go by ourselves, having said goodbye to the servers */
}

void
nx_mac_look (int dark, unsigned rgb)
{
	NSColor *c = [NSColor colorWithSRGBRed:(rgb >> 16 & 255) / 255.0 green:(rgb >> 8 & 255) / 255.0 blue:(rgb & 255) / 255.0 alpha:1];

	[NSApp setAppearance:[NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
	/* the title bar goes on from what's under it */
	[main_window setTitlebarAppearsTransparent:YES];
	[main_window setBackgroundColor:c];
}

/* ── Notification Center ───────────────────────────────────────────── */

@interface NxNotify : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation NxNotify
- (void)userNotificationCenter:(UNUserNotificationCenter *)c willPresentNotification:(UNNotification *)n
	withCompletionHandler:(void (^)(UNNotificationPresentationOptions))done
{
	/* whether to say it while nexchat is in front was decided by who sent it */
	done (UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList);
}
- (void)userNotificationCenter:(UNUserNotificationCenter *)c didReceiveNotificationResponse:(UNNotificationResponse *)r
	withCompletionHandler:(void (^)(void))done
{
	NSString *tab = [[[[r notification] request] content] threadIdentifier];

	if ([r isKindOfClass:[UNTextInputNotificationResponse class]])
		nx_mac_notification ([tab UTF8String], [[(UNTextInputNotificationResponse *) r userText] UTF8String]);
	else if ([[r actionIdentifier] isEqualToString:UNNotificationDefaultActionIdentifier])
		nx_mac_notification ([tab UTF8String], NULL);
	done ();
}
@end

static NxNotify *notify;
static BOOL notify_broken;		/* the system won't take ours (a copy it doesn't trust) */

static UNUserNotificationCenter *
notification_center (void)
{
	UNUserNotificationCenter *c;

	/* asking without a bundle ends the program */
	if (notify_broken || ![[[NSBundle mainBundle] bundlePath] hasSuffix:@".app"])
		return nil;
	c = [UNUserNotificationCenter currentNotificationCenter];
	if (!notify)
	{
		UNTextInputNotificationAction *reply = [UNTextInputNotificationAction actionWithIdentifier:@"reply" title:@"Reply"
			options:0 textInputButtonTitle:@"Send" textInputPlaceholder:@"Message"];
		notify = [[NxNotify alloc] init];
		[c setDelegate:notify];
		[c setNotificationCategories:[NSSet setWithObject:[UNNotificationCategory categoryWithIdentifier:@"message"
			actions:@[reply] intentIdentifiers:@[] options:0]]];
		[c requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionBadge | UNAuthorizationOptionSound
			completionHandler:^(BOOL ok, NSError *e) { if (e) notify_broken = YES; }];
	}
	return c;
}

int
nx_mac_notify (const char *title, const char *body, const char *tab)
{
	UNUserNotificationCenter *c = notification_center ();
	UNMutableNotificationContent *n;

	if (!c)
		return 0;
	n = [[UNMutableNotificationContent alloc] init];
	[n setTitle:str (title)];
	[n setBody:str (body)];
	[n setThreadIdentifier:str (tab)];
	if (*tab)
		[n setCategoryIdentifier:@"message"];
	[c addNotificationRequest:[UNNotificationRequest requestWithIdentifier:[[NSUUID UUID] UUIDString] content:n trigger:nil]
		withCompletionHandler:nil];
	return 1;
}

void
nx_mac_unnotify (const char *tab)
{
	UNUserNotificationCenter *c = notify ? notification_center () : nil;
	NSString *read = str (tab);

	[c getDeliveredNotificationsWithCompletionHandler:^(NSArray<UNNotification *> *all) {
		NSMutableArray *ids = [NSMutableArray array];
		for (UNNotification *n in all)
			if ([[[[n request] content] threadIdentifier] isEqualToString:read])
				[ids addObject:[[n request] identifier]];
		[c removeDeliveredNotificationsWithIdentifiers:ids];
	}];
}

/* ── the menu bar icon ─────────────────────────────────────────────── */

@interface NxTray : NSObject <NSMenuDelegate>
@end

static NSStatusItem *status;
static NxTray *tray;

@implementation NxTray
- (void)pick:(NSMenuItem *)i { nx_tray_picked ((int) [i tag]); }
/* a click: the menu, as every icon up there. With Option, or the other button: the
   window comes or goes */
- (void)clicked:(id)sender
{
	NSEvent *e = [NSApp currentEvent];

	if ([e type] == NSEventTypeRightMouseUp || [e modifierFlags] & NSEventModifierFlagOption)
	{
		nx_tray_clicked ();
		return;
	}
	[status setMenu:status_menu ()];
	[[status button] performClick:nil];
	[status setMenu:nil];
}
@end

/* the items from *i on that are this deep */
static NSMenu *
submenu (const nx_tray_item *items, int n, int *i, int depth)
{
	NSMenu *m = [[NSMenu alloc] initWithTitle:@""];

	[m setAutoenablesItems:NO];
	while (*i < n && items[*i].depth >= depth)
	{
		const nx_tray_item *it = &items[(*i)++];
		NSMenuItem *mi;

		if (!it->label)
		{
			[m addItem:[NSMenuItem separatorItem]];
			continue;
		}
		mi = [m addItemWithTitle:str (it->label) action:@selector (pick:) keyEquivalent:@""];
		[mi setTarget:tray];
		[mi setTag:it->id];
		[mi setEnabled:!it->off];
		[mi setState:it->on > 0 ? NSControlStateValueOn : NSControlStateValueOff];
		if (*i < n && items[*i].depth > it->depth)
			[mi setSubmenu:submenu (items, n, i, depth + 1)];
	}
	return m;
}

static NSMenu *
status_menu (void)
{
	int n, i = 0;
	const nx_tray_item *items = nx_tray_items (&n);

	if (!tray)
		tray = [[NxTray alloc] init];
	return submenu (items, n, &i, 0);
}

void
nx_tray_set (int state, int count, const char *tooltip)
{
	int n, y;
	const unsigned char *p = nx_tray_pixels (state, &n);
	NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:n pixelsHigh:n
		bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
		bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:n * 4 bitsPerPixel:32];
	NSImage *im = [[NSImage alloc] initWithSize:NSMakeSize (18, 18)];

	for (y = 0; y < n; y++)
		memcpy ([rep bitmapData] + y * [rep bytesPerRow], p + y * n * 4, (size_t) n * 4);
	[im addRepresentation:rep];
	[im setAccessibilityDescription:str (tooltip)];
	[[status button] setImage:im];
	[[status button] setImagePosition:count > 0 ? NSImageLeading : NSImageOnly];
	[[status button] setTitle:count > 0 ? [NSString stringWithFormat:@" %d", count] : @""];
	[[status button] setToolTip:str (tooltip)];
}

int
nx_tray_new (void)
{
	if (!tray)
		tray = [[NxTray alloc] init];
	status = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
	[status setAutosaveName:@"nexchat"];		/* where the user drags it */
	[[status button] setTarget:tray];
	[[status button] setAction:@selector (clicked:)];
	[[status button] sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];
	nx_tray_set (NX_TRAY_QUIET, 0, "nexchat");
	return 1;
}

void
nx_tray_free (void)
{
	if (status)
		[[NSStatusBar systemStatusBar] removeStatusItem:status];
	status = nil;
}

/* ── what the system tells ─────────────────────────────────────────── */

@interface NxSystemObserver : NSObject
@end

@implementation NxSystemObserver
- (void)didWake:(NSNotification *)n { nx_mac_network_back (); }
- (void)willSleep:(NSNotification *)n { nx_mac_locked (1); }
- (void)screenLocked:(NSNotification *)n { nx_mac_locked (1); }
- (void)screenUnlocked:(NSNotification *)n { nx_mac_locked (0); }
@end

static NxSystemObserver *observer;
static nw_path_monitor_t monitor;
static NSString *path_key;		/* the interfaces last seen up; nil: none yet, "": down */

/* back after being down, or another network (Wi-Fi to Ethernet, another
   Wi-Fi): connections made over the old one are dead even if no error has
   come yet */
static void
path_changed (nw_path_t path)
{
	NSMutableString *k = [NSMutableString string];

	if (nw_path_get_status (path) == nw_path_status_satisfied)
		nw_path_enumerate_interfaces (path, ^bool (nw_interface_t i) {
			[k appendFormat:@"%s,", nw_interface_get_name (i)];
			return true;
		});
	if (path_key && [k length] && ![k isEqualToString:path_key])
		nx_mac_network_back ();
	path_key = k;
}

static void tray_check (void);

void
nx_mac_install (void)
{
	id delegate = [NSApp delegate];
	NSNotificationCenter *ws = [[NSWorkspace sharedWorkspace] notificationCenter];
	NSDistributedNotificationCenter *ds = [NSDistributedNotificationCenter defaultCenter];

	if (observer)
		return;
	if (delegate)
	{
		class_addMethod ([delegate class], @selector(application:openURLs:), (IMP) open_urls, "v@:@@");
		class_addMethod ([delegate class], @selector(applicationShouldHandleReopen:hasVisibleWindows:), (IMP) reopen, "c@:@c");
		class_addMethod ([delegate class], @selector(applicationDockMenu:), (IMP) dock_menu, "@@:@");
		class_replaceMethod ([delegate class], @selector(applicationShouldTerminate:), (IMP) should_quit, "Q@:@");
		/* AppKit asks a delegate what it implements when it's set */
		[NSApp setDelegate:nil];
		[NSApp setDelegate:delegate];
	}
	for (NSWindow *w in [NSApp windows])
		if (!main_window && [w isKindOfClass:NSClassFromString (@"MayagWindow")])
			main_window = w;
	/* where it was, and as big */
	[main_window setFrameUsingName:@"nexchat"];
	[main_window setFrameAutosaveName:@"nexchat"];
	if (getenv ("NEXCHAT_TRAY_CHECK"))
		tray_check ();
	else
		(void) notification_center ();		/* asks, the first time */
	observer = [[NxSystemObserver alloc] init];
	[ws addObserver:observer selector:@selector(didWake:) name:NSWorkspaceDidWakeNotification object:nil];
	[ws addObserver:observer selector:@selector(willSleep:) name:NSWorkspaceWillSleepNotification object:nil];
	/* not public constants, but what every lock-aware Mac app listens to */
	[ds addObserver:observer selector:@selector(screenLocked:) name:@"com.apple.screenIsLocked" object:nil];
	[ds addObserver:observer selector:@selector(screenUnlocked:) name:@"com.apple.screenIsUnlocked" object:nil];

	monitor = nw_path_monitor_create ();
	nw_path_monitor_set_queue (monitor, dispatch_get_main_queue ());
	nw_path_monitor_set_update_handler (monitor, ^(nw_path_t p) { path_changed (p); });
	nw_path_monitor_start (monitor);
}

/* NEXCHAT_TRAY_CHECK (osx/check-app.sh): what a click would do, said on stderr,
   then quit the way ⌘Q does */
static void
tray_check (void)
{
	__block int step = 0, waited = 0;
	[NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *timer) {
		const BOOL shown = !nx_window_hidden ();
		/* each step once the one before has happened, or 4 s later */
		if (step > 0 && shown == (step == 1) && ++waited < 40)
			return;
		waited = 0;
		switch (step++)
		{
		case 0:
			fprintf (stderr, "tray: icon=%d items=%d window=%d\n", [[status button] image] != nil,
						(int) [status_menu () numberOfItems], shown);
			[main_window performClose:nil];
			break;
		case 1:
			fprintf (stderr, "tray: closed, window=%d\n", shown);
			reopen (nil, nil, NSApp, NO);
			break;
		case 2:
			fprintf (stderr, "tray: reopened, window=%d\n", shown);
			[timer invalidate];
			[NSApp terminate:nil];
		}
	}];
}

void
nx_mac_badge (int count)
{
	[[NSApp dockTile] setBadgeLabel:count > 0 ? (count > 99 ? @"99+" : [NSString stringWithFormat:@"%d", count]) : nil];
}

void
nx_mac_attention (void)
{
	/* once, and it stops by itself when the app comes to the front */
	if (![NSApp isActive])
		[NSApp requestUserAttention:NSInformationalRequest];
}

/* ── files ─────────────────────────────────────────────────────────── */

void
nx_mac_choose_file (const char *title, const char *initial, int flags, nx_files_done done, void *ud)
{
	NSOpenPanel *open = flags & NX_FILE_SAVE ? nil : [NSOpenPanel openPanel];
	NSSavePanel *panel = open ? open : [NSSavePanel savePanel];
	NSString *at = [str (initial) stringByExpandingTildeInPath];
	BOOL dir = NO;

	[open setCanChooseDirectories:(flags & NX_FILE_FOLDER) != 0];
	[open setCanChooseFiles:(flags & NX_FILE_FOLDER) == 0];
	[open setAllowsMultipleSelection:(flags & NX_FILE_MULTI) != 0];
	[panel setCanCreateDirectories:YES];
	[panel setMessage:str (title)];
	if ([at isAbsolutePath])
	{
		[[NSFileManager defaultManager] fileExistsAtPath:at isDirectory:&dir];
		[panel setDirectoryURL:[NSURL fileURLWithPath:dir ? at : [at stringByDeletingLastPathComponent] isDirectory:YES]];
	}
	if (!open && !dir && [at length])
		[panel setNameFieldStringValue:[at lastPathComponent]];
	[panel beginWithCompletionHandler:^(NSModalResponse r) {
		if (r == NSModalResponseOK)
			for (NSURL *u in open ? [open URLs] : @[[panel URL]])
				nx_mac_file_chosen (done, ud, [u fileSystemRepresentation]);
		nx_mac_file_chosen (done, ud, NULL);
	}];
}

/* ── the menu bar ──────────────────────────────────────────────────── */

/* one of our windows is in front, not a file panel */
static BOOL
ours_in_front (void)
{
	Class c = NSClassFromString (@"MayagWindow");
	return c && [[NSApp keyWindow] isKindOfClass:c];
}

/* The item's shortcut was typed, not the item picked. mayag reads keys before
   AppKit does, so the program has already done what it's bound to. */
static BOOL
typed (NSMenuItem *i)
{
	NSEvent *e = [NSApp currentEvent];
	return [e type] == NSEventTypeKeyDown && [[i keyEquivalent] length]
		&& [[[e charactersIgnoringModifiers] lowercaseString] isEqualToString:[i keyEquivalent]];
}

@interface NxMenuTarget : NSObject
@end

@implementation NxMenuTarget
- (void)pick:(NSMenuItem *)i
{
	if (!typed (i))
		nx_mac_menu_picked ((int) [i tag]);
}
/* Cut, Copy, Paste, Select All, Close: for whichever window is in front. One
   of ours takes it as the key it stands for; a file panel as the action. */
- (void)edit:(NSMenuItem *)i
{
	NSWindow *w = [NSApp keyWindow];
	NSString *k = [i keyEquivalent];

	if (!ours_in_front ())
		[NSApp sendAction:NSSelectorFromString ([i representedObject]) to:nil from:i];
	else if (!typed (i))
		[NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
			modifierFlags:[i keyEquivalentModifierMask] timestamp:[[NSProcessInfo processInfo] systemUptime]
			windowNumber:[w windowNumber] context:nil characters:k charactersIgnoringModifiers:k
			isARepeat:NO keyCode:(unsigned short) [i tag]] atStart:NO];
}
@end

static NxMenuTarget *target;
static NSMenu *bar, *window_menu, *help_menu;
static NSMutableArray<NSMenu *> *menus;	/* the ones being filled, innermost last */
static BOOL gap;				/* a separator, if anything follows it */
static int tracking;

static NSMenuItem *
add (NSString *label, SEL action, NSString *key)
{
	NSMenu *m = [menus lastObject];

	if (gap && [m numberOfItems])
		[m addItem:[NSMenuItem separatorItem]];
	gap = NO;
	return [m addItemWithTitle:label action:action keyEquivalent:key];
}

static NSMenuItem *
add_ours (NSString *label, NSString *key, int id)
{
	NSMenuItem *i = add (label, @selector (pick:), key);
	[i setTarget:target];
	[i setTag:id];
	return i;
}

static void
add_edit (NSString *label, NSString *key, int code, NSString *action)
{
	NSMenuItem *i = add (label, @selector (edit:), key);
	[i setTarget:target];
	[i setTag:code];
	[i setRepresentedObject:action];
}

int
nx_mac_menu_busy (void)
{
	return tracking > 0;
}

void
nx_mac_menu_begin (void)
{
	if (!target)
	{
		NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
		target = [[NxMenuTarget alloc] init];
		[nc addObserverForName:NSMenuDidBeginTrackingNotification object:nil queue:nil
			usingBlock:^(NSNotification *n) { tracking++; }];
		[nc addObserverForName:NSMenuDidEndTrackingNotification object:nil queue:nil
			usingBlock:^(NSNotification *n) { if (tracking) tracking--; }];
	}
	bar = [[NSMenu alloc] initWithTitle:@""];
	menus = [NSMutableArray arrayWithObject:bar];
	window_menu = help_menu = nil;

	nx_mac_menu_open ("nexchat");
	add_ours (@"About nexchat", @"", NX_MAC_ABOUT);
	gap = YES;
	add_ours (@"Preferences…", @",", NX_MAC_PREFS);
	gap = YES;
	add (@"Hide nexchat", @selector (hide:), @"h");
	[add (@"Hide Others", @selector (hideOtherApplications:), @"h")
		setKeyEquivalentModifierMask:NSEventModifierFlagCommand | NSEventModifierFlagOption];
	add (@"Show All", @selector (unhideAllApplications:), @"");
	gap = YES;
	add (@"Quit nexchat", @selector (terminate:), @"q");
	nx_mac_menu_close ();
}

void
nx_mac_menu_open (const char *title)
{
	NSMenu *m = [[NSMenu alloc] initWithTitle:str (title)];
	NSMenuItem *i = add ([m title], NULL, @"");

	if ([menus count] == 1 && [[m title] isEqualToString:@"Window"])
		window_menu = m;
	if ([menus count] == 1 && [[m title] isEqualToString:@"Help"])
		help_menu = m;
	[i setSubmenu:m];
	[menus addObject:m];
	if (m == window_menu)
	{
		add (@"Minimize", @selector (performMiniaturize:), @"m");
		add (@"Zoom", @selector (performZoom:), @"");
		[add (@"Enter Full Screen", @selector (toggleFullScreen:), @"f")
			setKeyEquivalentModifierMask:NSEventModifierFlagCommand | NSEventModifierFlagControl];
		add (@"Bring All to Front", @selector (arrangeInFront:), @"");
		gap = YES;
	}
}

/* "⇧⌘G": the key, and its modifiers in mods */
static NSString *
shortcut (NSString *s, NSEventModifierFlags *mods)
{
	NSString *signs = @"⌘⇧⌃⌥";
	const NSEventModifierFlags flags[] = {NSEventModifierFlagCommand, NSEventModifierFlagShift,
		NSEventModifierFlagControl, NSEventModifierFlagOption};

	*mods = 0;
	while ([s length] > 1)
	{
		NSRange r = [signs rangeOfString:[s substringToIndex:1]];
		if (r.location == NSNotFound)
			break;
		*mods |= flags[r.location];
		s = [s substringFromIndex:1];
	}
	if ([s length] > 1 && [s characterAtIndex:0] == 'F')
	{
		unichar c = (unichar) (NSF1FunctionKey + [[s substringFromIndex:1] intValue] - 1);
		return [NSString stringWithCharacters:&c length:1];
	}
	return [s length] == 1 ? [s lowercaseString] : @"";
}

void
nx_mac_menu_item (const char *label, const char *keys, int on, int enabled, int id)
{
	NSEventModifierFlags mods;
	NSString *key = shortcut (str (keys), &mods);
	NSMenuItem *i;

	if (id == NX_MAC_CLOSE)
	{
		add_edit (str (label), @"w", 13, @"performClose:");
		return;
	}
	i = add_ours (str (label), key, id);
	if ([key length])
		[i setKeyEquivalentModifierMask:mods];
	[i setState:on ? NSControlStateValueOn : NSControlStateValueOff];
	/* no action is what greys an item */
	if (!enabled)
		[i setAction:NULL];
}

void
nx_mac_menu_separator (void)
{
	gap = YES;
}

void
nx_mac_menu_close (void)
{
	NSString *was = [[menus lastObject] title];

	gap = NO;
	[menus removeLastObject];
	/* where every Mac app has it: after File */
	if ([menus count] == 1 && [was isEqualToString:@"File"])
	{
		nx_mac_menu_open ("Edit");
		add_edit (@"Undo", @"z", 6, @"undo:");
		add_edit (@"Redo", @"z", 6, @"redo:");
		[[[menus lastObject] itemWithTitle:@"Redo"] setKeyEquivalentModifierMask:NSEventModifierFlagCommand | NSEventModifierFlagShift];
		gap = YES;
		add_edit (@"Cut", @"x", 7, @"cut:");
		add_edit (@"Copy", @"c", 8, @"copy:");
		add_edit (@"Paste", @"v", 9, @"paste:");
		add_edit (@"Select All", @"a", 0, @"selectAll:");
		nx_mac_menu_close ();
	}
}

void
nx_mac_menu_end (void)
{
	[NSApp setMainMenu:bar];
	[NSApp setWindowsMenu:window_menu];
	[NSApp setHelpMenu:help_menu];
	menus = nil;
}

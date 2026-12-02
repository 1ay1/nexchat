/* tests/ux/maccursor.m: move the real mouse to points inside a window and
   print the cursor macOS actually shows there (NSCursor currentSystemCursor),
   named by matching it against AppKit's standard cursors. For checking that
   the pointer shape follows what's under it (I-beam over text, hand over
   links, resize over dividers) the way it does in a native app.

   usage: maccursor PID CONTENT_HEIGHT [click:X,Y] X,Y[@ms] ...
     PID             the app; its frontmost window is used
     CONTENT_HEIGHT  window content height in points (title bar = frame - this);
                     0: a standard 28pt title bar
     X,Y             points from the content's top-left; @ms waits that long
                     before reading (default 250)
     click:X,Y       click there first (to make the app active)
   prints: "X,Y name" per point
   build: clang -fobjc-arc -framework AppKit tests/ux/maccursor.m -o maccursor */
#import <AppKit/AppKit.h>
#include <unistd.h>

static NSData *
cursor_png (NSCursor *c)
{
	NSImage *img = [c image];
	CGImageRef cg = [img CGImageForProposedRect:NULL context:nil hints:nil];
	NSBitmapImageRep *rep;

	if (!cg)
		return nil;
	rep = [[NSBitmapImageRep alloc] initWithCGImage:cg];
	return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

static NSString *
cursor_name (NSCursor *c, NSDictionary<NSString *, NSCursor *> *known)
{
	NSData *png = cursor_png (c);

	for (NSString *k in known)
	{
		NSCursor *s = known[k];
		if (NSEqualPoints ([s hotSpot], [c hotSpot]) && NSEqualSizes ([[s image] size], [[c image] size])
			&& [cursor_png (s) isEqualToData:png])
			return k;
	}
	return [NSString stringWithFormat:@"?(hot %.0f,%.0f size %.0fx%.0f)",
			[c hotSpot].x, [c hotSpot].y, [[c image] size].width, [[c image] size].height];
}

static void
post (CGEventType t, CGPoint p)
{
	CGEventRef e = CGEventCreateMouseEvent (NULL, t, p, kCGMouseButtonLeft);
	CGEventPost (kCGHIDEventTap, e);
	CFRelease (e);
}

int
main (int argc, char **argv)
{
	@autoreleasepool
	{
		NSMutableDictionary *known = [NSMutableDictionary dictionary];
		CGRect bounds = CGRectZero;
		CFArrayRef list;
		pid_t pid;
		double ch, top;
		int i;

		if (argc < 2)
			return 2;
		/* the standard cursors are nil until there's an NSApplication */
		[NSApplication sharedApplication];

		known[@"arrow"] = [NSCursor arrowCursor];
		known[@"ibeam"] = [NSCursor IBeamCursor];
		known[@"hand"] = [NSCursor pointingHandCursor];
		known[@"crosshair"] = [NSCursor crosshairCursor];
		known[@"resize-lr"] = [NSCursor resizeLeftRightCursor];
		known[@"resize-ud"] = [NSCursor resizeUpDownCursor];
		known[@"resize-l"] = [NSCursor resizeLeftCursor];
		known[@"resize-r"] = [NSCursor resizeRightCursor];
		known[@"resize-u"] = [NSCursor resizeUpCursor];
		known[@"resize-d"] = [NSCursor resizeDownCursor];
		known[@"closed-hand"] = [NSCursor closedHandCursor];
		known[@"open-hand"] = [NSCursor openHandCursor];
		known[@"not-allowed"] = [NSCursor operationNotAllowedCursor];
		known[@"copy"] = [NSCursor dragCopyCursor];
		known[@"link"] = [NSCursor dragLinkCursor];
		known[@"context-menu"] = [NSCursor contextualMenuCursor];
		known[@"ibeam-vertical"] = [NSCursor IBeamCursorForVerticalLayout];
		if (@available (macOS 15.0, *))
		{
			known[@"column-resize"] = [NSCursor columnResizeCursor];
			known[@"row-resize"] = [NSCursor rowResizeCursor];
			known[@"zoom-in"] = [NSCursor zoomInCursor];
			known[@"zoom-out"] = [NSCursor zoomOutCursor];
			known[@"frame-resize-ew"] = [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionLeft
																		inDirections:NSCursorFrameResizeDirectionsAll];
		}

		if (!strcmp (argv[1], "--list"))
		{
			NSCursor *cur = [NSCursor currentSystemCursor];
			for (NSString *k in known)
				printf ("%-16s hot %.0f,%.0f size %.0fx%.0f\n", [k UTF8String], [known[k] hotSpot].x,
						[known[k] hotSpot].y, [[known[k] image] size].width, [[known[k] image] size].height);
			printf ("current          hot %.0f,%.0f size %.0fx%.0f\n", [cur hotSpot].x, [cur hotSpot].y,
					[[cur image] size].width, [[cur image] size].height);
			return 0;
		}
		if (argc < 4)
			return 2;
		pid = atoi (argv[1]);
		ch = atof (argv[2]);

		/* bring it to the front: a window under another app's gets no
		   events, and an app started from a shell doesn't come forward */
		[[NSRunningApplication runningApplicationWithProcessIdentifier:pid]
			activateWithOptions:NSApplicationActivateAllWindows];
		if (getenv ("MACCURSOR_RAISE"))
		{
			/* macOS 14+ may ignore that from a background process; System
			   Events isn't ignored (needs Automation permission) */
			char cmd[256];
			snprintf (cmd, sizeof cmd, "osascript -e 'tell application \"System Events\" to set frontmost of "
					  "(first process whose unix id is %d) to true' >/dev/null 2>&1", (int) pid);
			system (cmd);
		}
		usleep (400000);

		/* the app's frontmost normal window (layer 0) */
		list = CGWindowListCopyWindowInfo (kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
										   kCGNullWindowID);
		for (NSDictionary *w in (__bridge NSArray *) list)
		{
			if ([w[(id) kCGWindowOwnerPID] intValue] == pid && [w[(id) kCGWindowLayer] intValue] == 0)
			{
				CGRectMakeWithDictionaryRepresentation ((__bridge CFDictionaryRef) w[(id) kCGWindowBounds], &bounds);
				break;
			}
		}
		CFRelease (list);
		if (CGRectIsEmpty (bounds))
		{
			fprintf (stderr, "maccursor: no window for pid %d\n", pid);
			return 1;
		}
		top = bounds.origin.y + (ch > 0 ? bounds.size.height - ch : 28);
		fprintf (stderr, "maccursor: window %.0f,%.0f %.0fx%.0f, title bar %.0f\n", bounds.origin.x,
				 bounds.origin.y, bounds.size.width, bounds.size.height, bounds.size.height - ch);

		for (i = 3; i < argc; i++)
		{
			const char *a = argv[i];
			int click = !strncmp (a, "click:", 6);
			double x, y;
			int ms = 250;
			const char *at = strchr (a, '@');
			CGPoint p;

			if (click)
				a += 6;
			if (sscanf (a, "%lf,%lf", &x, &y) != 2)
				return 2;
			if (at)
				ms = atoi (at + 1);
			p = CGPointMake (bounds.origin.x + x, top + y);
			if (getenv ("MACCURSOR_TIME"))
				fprintf (stderr, "move %.0f,%.0f @%.3f\n", x, y, [NSDate timeIntervalSinceReferenceDate]);
			/* arrive the way a hand does: a couple of moves, not a jump */
			post (kCGEventMouseMoved, CGPointMake (p.x - 3, p.y - 2));
			usleep (30000);
			post (kCGEventMouseMoved, p);
			if (click)
			{
				usleep (50000);
				post (kCGEventLeftMouseDown, p);
				usleep (50000);
				post (kCGEventLeftMouseUp, p);
				usleep (ms * 1000);
				continue;
			}
			usleep (ms * 1000);
			{
				/* whose window is on top there (front to back order) */
				CFArrayRef l = CGWindowListCopyWindowInfo (kCGWindowListOptionOnScreenOnly
														   | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
				for (NSDictionary *w in (__bridge NSArray *) l)
				{
					CGRect r;
					CGRectMakeWithDictionaryRepresentation ((__bridge CFDictionaryRef) w[(id) kCGWindowBounds], &r);
					if (CGRectContainsPoint (r, p) && [w[(id) kCGWindowAlpha] doubleValue] > 0)
					{
						if ([w[(id) kCGWindowOwnerPID] intValue] != pid)
							fprintf (stderr, "maccursor: %.0f,%.0f is under %s's window (layer %d)\n", x, y,
									 [w[(id) kCGWindowOwnerName] UTF8String], [w[(id) kCGWindowLayer] intValue]);
						break;
					}
				}
				CFRelease (l);
			}
			printf ("%.0f,%.0f %s", x, y, [cursor_name ([NSCursor currentSystemCursor], known) UTF8String]);
			if (getenv ("MACCURSOR_TIME"))
				printf (" @%.3f", [NSDate timeIntervalSinceReferenceDate]);
			{
				CGEventRef ev = CGEventCreate (NULL);
				CGPoint at = CGEventGetLocation (ev);
				CFRelease (ev);
				if (fabs (at.x - p.x) > 1 || fabs (at.y - p.y) > 1)
					printf (" (mouse is at %.0f,%.0f, not %.0f,%.0f: no accessibility permission?)", at.x, at.y, p.x, p.y);
			}
			printf ("\n");
			fflush (stdout);
		}
	}
	return 0;
}

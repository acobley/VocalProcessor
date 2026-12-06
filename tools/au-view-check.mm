// Opens the installed AU's Cocoa view the way an AU host does
// (kAudioUnitProperty_CocoaUI -> uiViewForAudioUnit:withSize:), puts it in
// a window, saves a PNG of it, then closes it and opens it again - the
// path that crashed SimpleDaw when the plug-in had no editor.
//
//   clang++ -std=c++17 -fobjc-arc tools/au-view-check.mm -framework AppKit \
//       -framework AudioToolbox -framework CoreAudioKit -o /tmp/au-view-check
//   /tmp/au-view-check /tmp/vp-editor.png [preset index]
#import <AppKit/AppKit.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#include <cstdio>

static NSView* openView (AudioUnit au)
{
	UInt32 size = 0;
	Boolean writable = false;
	if (AudioUnitGetPropertyInfo (au, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &size, &writable) != noErr)
		return nil;
	AudioUnitCocoaViewInfo* info = (AudioUnitCocoaViewInfo*) malloc (size);
	AudioUnitGetProperty (au, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size);
	NSURL* url = (__bridge_transfer NSURL*) info->mCocoaAUViewBundleLocation;
	NSString* cls = (__bridge_transfer NSString*) info->mCocoaAUViewClass[0];
	free (info);
	NSBundle* bundle = [NSBundle bundleWithURL:url];
	Class factoryClass = [bundle classNamed:cls];
	id<AUCocoaUIBase> factory = [[factoryClass alloc] init];
	return [factory uiViewForAudioUnit:au withSize:NSMakeSize (800, 600)];
}

int main (int argc, const char** argv)
{
	@autoreleasepool
	{
		[NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];

		AudioComponentDescription d = { kAudioUnitType_Effect, 'VoPr', 'AECo', 0, 0 };
		AudioComponent comp = AudioComponentFindNext (nullptr, &d);
		AudioUnit au = nullptr;
		if (! comp || AudioComponentInstanceNew (comp, &au) != noErr || AudioUnitInitialize (au) != noErr)
		{
			std::printf ("could not load the AU\n");
			return 1;
		}
		if (argc > 2)
		{
			// Optional: a factory preset to show in the picture.
			AUPreset first = { atoi (argv[2]), CFSTR ("") };
			AudioUnitSetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &first, sizeof first);
		}
		for (int pass = 0; pass < 2; ++pass)
		{
			NSView* view = openView (au);
			if (view == nil)
			{
				std::printf ("pass %d: no view\n", pass);
				return 1;
			}
			NSRect r = [view frame];
			std::printf ("pass %d: view %.0f x %.0f\n", pass, r.size.width, r.size.height);
			NSWindow* window = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled
			                                                 backing:NSBackingStoreBuffered defer:NO];
			[window setReleasedWhenClosed:NO];
			[window setContentView:view];
			[window orderFront:nil];
			[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.6]];
			if (pass == 0 && argc > 2)
			{
				AUPreset chosen = { atoi (argv[2]), CFSTR ("") };
				AudioUnitSetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &chosen, sizeof chosen);
				[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.8]];
			}
			if (pass == 0 && argc > 1)
			{
				NSBitmapImageRep* rep = [view bitmapImageRepForCachingDisplayInRect:[view bounds]];
				[view cacheDisplayInRect:[view bounds] toBitmapImageRep:rep];
				NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
				[png writeToFile:[NSString stringWithUTF8String:argv[1]] atomically:YES];
			}
			// Choose a preset while the view is open: the controls must follow.
			AUPreset preset = { 3, CFSTR ("Loud Hailer") };
			AudioUnitSetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &preset, sizeof preset);
			[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
			[window setContentView:nil];
			[window close];
			view = nil;
			[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.2]];
		}
		AudioUnitUninitialize (au);
		AudioComponentInstanceDispose (au);
		std::printf ("OK\n");
	}
	return 0;
}

#import <Cocoa/Cocoa.h>
#import <CoreAudio/CoreAudio.h>
#include <math.h>
#include "kin.h"

static const AudioObjectPropertyAddress defaultOutput = {kAudioHardwarePropertyDefaultOutputDevice,
                                                         kAudioObjectPropertyScopeGlobal, 0};
static const AudioObjectPropertyAddress outputChanges[] = {
    {kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyScopeOutput,
     kAudioObjectPropertyElementWildcard},
    {kAudioDevicePropertyMute, kAudioObjectPropertyScopeOutput,
     kAudioObjectPropertyElementWildcard}};

static const int sizes[] = {48, 72, 108};
static const int tricks[] = {MEOW, SPIN, LOADING, ROLL, PURR, STRETCH};

static NSBitmapImageRep *bitmap(int side) {
    return [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                   pixelsWide:side
                                                   pixelsHigh:side
                                                bitsPerSample:8
                                              samplesPerPixel:4
                                                     hasAlpha:YES
                                                     isPlanar:NO
                                               colorSpaceName:NSDeviceRGBColorSpace
                                                 bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
                                                  bytesPerRow:side * 4
                                                 bitsPerPixel:32];
}

@interface PetView : NSView
@end

@implementation PetView {
    NSBitmapImageRep *image;
}
- (void)drawRect:(NSRect)rect {
    (void)rect;
    int side = MIN(512, (int)round(NSWidth(self.bounds) * self.window.backingScaleFactor));
    if (image.pixelsWide != side)
        image = bitmap(side);
    if (!image.bitmapData)
        return;
    memcpy(image.bitmapData, kin_render(side), side * side * 4);
    [image drawInRect:self.bounds
              fromRect:NSZeroRect
             operation:NSCompositingOperationCopy
              fraction:1
        respectFlipped:NO
                 hints:nil];
}
@end

@interface Companion : NSObject <NSApplicationDelegate, NSMenuDelegate>
@end

@implementation Companion {
    NSPanel *panel;
    NSStatusItem *status;
    NSTimer *timer;
    id monitor;
    NSTimeInterval previous;
    int refresh, pending;
    NSInteger pet, scale;
    NSMenuItem *play;
    AudioDeviceID output;
    AudioObjectPropertyListenerBlock routeListener, volumeListener;
    NSSound *playing;
    NSMenuItem *sound, *pointer;
    BOOL paused, asleep, pointerHidden, menuOpen;
}

// Quartz counts hides, so only balance requests that actually succeeded.
- (void)hidePointer:(BOOL)hide {
    if (hide == pointerHidden)
        return;
    CGError result = hide ? CGDisplayHideCursor(kCGNullDirectDisplay)
                          : CGDisplayShowCursor(kCGNullDirectDisplay);
    if (result == kCGErrorSuccess)
        pointerHidden = hide;
    else if (hide)
        pointer.state = NSControlStateValueOn;
}

- (void)menuWillOpen:(NSMenu *)menu {
    (void)menu;
    menuOpen = YES;
    [self hidePointer:NO];
}

- (void)menuDidClose:(NSMenu *)menu {
    (void)menu;
    menuOpen = NO;
}

- (void)togglePointer:(NSMenuItem *)item {
    item.state =
        item.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
}

- (void)schedule:(int)milliseconds {
    NSTimeInterval interval = milliseconds / 1000.0;
    if (milliseconds == 16)
        interval = ceil(refresh / 90.0) / refresh;
    if (timer && fabs(timer.timeInterval - interval) < 1e-6)
        return;
    [timer invalidate];
    timer = [NSTimer scheduledTimerWithTimeInterval:interval
                                             target:self
                                           selector:@selector(tick:)
                                           userInfo:nil
                                            repeats:YES];
    timer.tolerance = milliseconds > 16 ? 0.004 : 0;
}

- (void)tick:(NSTimer *)sender {
    (void)sender;
    NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    NSPoint mouse = NSEvent.mouseLocation;
    int held = (int)NSEvent.pressedMouseButtons & (LEFT | RIGHT | MIDDLE);
    // AppKit screen coordinates increase upwards. The shared engine uses y down.
    int side = sizes[scale];
    kin_tick(now - previous, mouse.x, -mouse.y, held | pending, side);
    if (sound.state == NSControlStateValueOn) {
        const unsigned char *wav = kin_sound();
        if (wav) {
            uint32_t bytes;
            memcpy(&bytes, wav + 40, sizeof(bytes));
            NSData *data = [NSData dataWithBytes:wav length:(NSUInteger)bytes + 44];
            [playing stop];
            playing = [[NSSound alloc] initWithData:data];
            if (![playing play])
                sound.state = NSControlStateValueOff;
        }
    }
    previous = now;
    pending = 0;

    NSPoint origin = NSMakePoint(round(kin_x() - side / 2), round(-kin_y() - side / 2));
    refresh = 60;
    for (NSScreen *screen in NSScreen.screens) {
        if (!NSPointInRect(mouse, screen.frame))
            continue;
        if (@available(macOS 12.0, *)) {
            NSInteger hz = screen.maximumFramesPerSecond;
            if (hz >= 40 && hz <= 600)
                refresh = (int)hz;
        }
        NSRect bounds =
            pointer.state == NSControlStateValueOff ? screen.frame : screen.visibleFrame;
        origin.x = MAX(NSMinX(bounds), MIN(origin.x, NSMaxX(bounds) - side));
        origin.y = MAX(NSMinY(bounds), MIN(origin.y, NSMaxY(bounds) - side));
        break;
    }
    if (!NSEqualPoints(origin, panel.frame.origin))
        [panel setFrameOrigin:origin];
    panel.contentView.needsDisplay = YES;
    [self hidePointer:panel.visible && !menuOpen && pointer.state == NSControlStateValueOff];
    [self schedule:kin_delay()];
}

- (void)handleMouse:(NSEvent *)event {
    if (!timer)
        return;
    switch (event.type) {
    case NSEventTypeLeftMouseDown:
        pending |= LEFT;
        break;
    case NSEventTypeRightMouseDown:
        pending |= RIGHT;
        break;
    case NSEventTypeOtherMouseDown:
        if (event.buttonNumber == 2)
            pending |= MIDDLE;
        break;
    case NSEventTypeScrollWheel: {
        CGFloat x = event.scrollingDeltaX, y = event.scrollingDeltaY;
        CGFloat delta = fabs(y) >= fabs(x) ? y : x;
        if (delta != 0)
            pending = (pending & ~REVERSE) | WHEEL | (delta > 0 ? REVERSE : 0);
        break;
    }
    default:
        break;
    }
    if (timer.timeInterval > .03) {
        [self schedule:16];
        timer.fireDate = NSDate.date;
    }
}

// Follow the default output device without monitoring keystrokes or opening a microphone.
- (void)trackOutput:(AudioDeviceID)device {
    if (device == output)
        return;
    for (size_t i = 0; i < sizeof(outputChanges) / sizeof(outputChanges[0]); ++i) {
        if (output)
            AudioObjectRemovePropertyListenerBlock(output, &outputChanges[i],
                                                   dispatch_get_main_queue(), volumeListener);
        if (device)
            AudioObjectAddPropertyListenerBlock(device, &outputChanges[i],
                                                dispatch_get_main_queue(), volumeListener);
    }
    output = device;
}

- (void)defaultOutputChanged {
    if (!timer)
        return;
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 bytes = sizeof(device);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &defaultOutput, 0, NULL, &bytes,
                                   &device) == noErr)
        [self trackOutput:device];
}

- (void)volumeChanged {
    if (timer && kin_action() != MEOW) {
        kin_play(MEOW);
        timer.fireDate = NSDate.date;
    }
}

- (void)stop {
    [self hidePointer:NO];
    [self trackOutput:kAudioObjectUnknown];
    if (routeListener)
        AudioObjectRemovePropertyListenerBlock(kAudioObjectSystemObject, &defaultOutput,
                                               dispatch_get_main_queue(), routeListener);
    routeListener = nil;
    volumeListener = nil;
    [playing stop];
    [timer invalidate];
    timer = nil;
    if (monitor)
        [NSEvent removeMonitor:monitor];
    monitor = nil;
    pending = 0;
    [panel orderOut:nil];
}

- (void)resume {
    if (paused || asleep || timer)
        return;
    NSEventMask events = NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown |
                         NSEventMaskOtherMouseDown | NSEventMaskScrollWheel | NSEventMaskMouseMoved;
    __weak Companion *owner = self;
    monitor = [NSEvent addGlobalMonitorForEventsMatchingMask:events
                                                     handler:^(NSEvent *event) {
                                                       [owner handleMouse:event];
                                                     }];
    previous = NSProcessInfo.processInfo.systemUptime;
    [self tick:nil];
    routeListener = ^(UInt32 count, const AudioObjectPropertyAddress *addresses) {
      (void)count;
      (void)addresses;
      [owner defaultOutputChanged];
    };
    volumeListener = ^(UInt32 count, const AudioObjectPropertyAddress *addresses) {
      (void)count;
      (void)addresses;
      [owner volumeChanged];
    };
    AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &defaultOutput,
                                        dispatch_get_main_queue(), routeListener);
    [self defaultOutputChanged];
    [panel orderFrontRegardless];
}

- (void)screenChanged:(NSNotification *)note {
    asleep = [note.name isEqualToString:NSWorkspaceScreensDidSleepNotification];
    if (asleep)
        [self stop];
    else
        [self resume];
}

- (void)choose:(NSMenuItem *)item {
    [item.menu itemAtIndex:pet].state = NSControlStateValueOff;
    [playing stop];
    pet = item.tag;
    item.state = NSControlStateValueOn;
    kin_pet((int)pet);
}

- (void)resize:(NSMenuItem *)item {
    [item.menu itemAtIndex:scale].state = NSControlStateValueOff;
    scale = item.tag;
    item.state = NSControlStateValueOn;
    [panel setContentSize:NSMakeSize(sizes[scale], sizes[scale])];
}

- (void)performTrick:(NSMenuItem *)item {
    if (!timer)
        return;
    // Menu tracking can suspend the timer. Consume that movement before the new trick
    // so the first frame doesn't cancel Call or Load.
    NSPoint mouse = NSEvent.mouseLocation;
    kin_tick(0, mouse.x, -mouse.y, 0, sizes[scale]);
    previous = NSProcessInfo.processInfo.systemUptime;
    pending = 0;
    kin_play(tricks[item.tag]);
    timer.fireDate = NSDate.date;
}

- (void)toggleSound:(NSMenuItem *)item {
    item.state =
        item.state == NSControlStateValueOn ? NSControlStateValueOff : NSControlStateValueOn;
    if (item.state == NSControlStateValueOff)
        [playing stop];
}

- (void)toggle:(NSMenuItem *)item {
    paused = !paused;
    item.title = paused ? @"Resume" : @"Pause";
    play.enabled = !paused;
    if (paused)
        [self stop];
    else
        [self resume];
}

- (NSMenu *)choices:(NSArray<NSString *> *)labels action:(SEL)action selected:(NSInteger)index {
    NSMenu *choices = [[NSMenu alloc] initWithTitle:@""];
    for (NSInteger i = 0; i < (NSInteger)labels.count; i++) {
        NSMenuItem *item = [choices addItemWithTitle:labels[i] action:action keyEquivalent:@""];
        item.target = self;
        item.tag = i;
        if (i == index)
            item.state = NSControlStateValueOn;
    }
    return choices;
}

- (void)setupMenu {
    pet = MIDNIGHT;
    status = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    NSImage *icon = [NSImage imageNamed:@"Pointerkin.png"];
    if (icon) {
        icon.size = NSMakeSize(18, 18);
        status.button.image = icon;
    } else {
        status.button.title = @"P";
    }
    status.button.toolTip = @"Pointerkin";
    status.button.accessibilityLabel = @"Pointerkin";
    NSArray *names = @[
        @"Maple (orange tabby)", @"Ink (black)", @"Pearl (white)", @"Mist (blue grey)",
        @"Chai (seal point)", @"Fern (red fox)"
    ];
    NSMenu *menu = [self choices:names action:@selector(choose:) selected:pet];
    menu.delegate = self;
    menu.autoenablesItems = NO;
    [menu addItem:NSMenuItem.separatorItem];

    play = [menu addItemWithTitle:@"Play" action:NULL keyEquivalent:@""];
    play.submenu = [self choices:@[ @"Call", @"Spin", @"Load", @"Roll", @"Hearts", @"Stretch" ]
                          action:@selector(performTrick:)
                        selected:-1];
    NSMenuItem *size = [menu addItemWithTitle:@"Size" action:NULL keyEquivalent:@""];
    size.submenu = [self choices:@[ @"Small", @"Medium", @"Large" ]
                          action:@selector(resize:)
                        selected:scale];
    sound = [menu addItemWithTitle:@"Sound" action:@selector(toggleSound:) keyEquivalent:@""];
    sound.target = self;
    pointer = [menu addItemWithTitle:@"Show pointer"
                              action:@selector(togglePointer:)
                       keyEquivalent:@""];
    pointer.target = self;
    [menu addItemWithTitle:@"Pause" action:@selector(toggle:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"Quit Pointerkin" action:@selector(terminate:) keyEquivalent:@"q"]
        .target = NSApp;
    status.menu = menu;
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    scale = 1;
    NSRect frame = NSMakeRect(0, 0, sizes[scale], sizes[scale]);
    panel = [[NSPanel alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                    backing:NSBackingStoreBuffered
                      defer:NO];
    panel.contentView = [[PetView alloc] initWithFrame:frame];
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.hasShadow = NO;
    panel.ignoresMouseEvents = YES;
    panel.hidesOnDeactivate = NO;
    panel.level = NSFloatingWindowLevel;
    panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
                               NSWindowCollectionBehaviorFullScreenAuxiliary |
                               NSWindowCollectionBehaviorIgnoresCycle;
    panel.animationBehavior = NSWindowAnimationBehaviorNone;
    [self setupMenu];
    NSNotificationCenter *center = NSWorkspace.sharedWorkspace.notificationCenter;
    [center addObserver:self
               selector:@selector(screenChanged:)
                   name:NSWorkspaceScreensDidSleepNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(screenChanged:)
                   name:NSWorkspaceScreensDidWakeNotification
                 object:nil];
    [self resume];
}

- (void)applicationWillTerminate:(NSNotification *)note {
    (void)note;
    [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:self];
    [self stop];
    [NSStatusBar.systemStatusBar removeStatusItem:status];
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        __attribute__((objc_precise_lifetime)) Companion *delegate = [Companion new];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}

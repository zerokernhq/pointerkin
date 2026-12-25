#import <Cocoa/Cocoa.h>
#include <stdio.h>

// A graphical session is required. Check geometry only, without capturing the screen.
static BOOL companionVisible(pid_t pid) {
    NSArray *windows = CFBridgingRelease(
        CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
    for (NSDictionary *window in windows) {
        if ([window[(__bridge NSString *)kCGWindowOwnerPID] intValue] != pid)
            continue;
        CGRect frame;
        NSDictionary *bounds = window[(__bridge NSString *)kCGWindowBounds];
        if (bounds &&
            CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)bounds, &frame) &&
            frame.size.width == 72 && frame.size.height == 72)
            return YES;
    }
    return NO;
}

int main(void) {
    @autoreleasepool {
        NSBundle *bundle = [NSBundle bundleWithURL:[NSURL fileURLWithPath:@"build/Pointerkin.app"]];
        NSString *icon = [bundle objectForInfoDictionaryKey:@"CFBundleIconFile"];
        if (!bundle.executableURL || !icon || ![bundle imageForResource:icon].valid ||
            ![bundle imageForResource:@"Pointerkin.png"].valid) {
            fputs("Expected the app bundle to contain the executable and both icons\n", stderr);
            return 1;
        }
        NSTask *task = [NSTask new];
        task.executableURL = bundle.executableURL;
        NSError *error;
        if (![task launchAndReturnError:&error]) {
            NSLog(@"Could not launch Pointerkin: %@", error);
            return 1;
        }

        BOOL requestedQuit = NO;
        for (int i = 0; i < 100 && task.running; ++i) {
            [NSThread sleepForTimeInterval:0.1];
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:NSDate.date];
            if (requestedQuit || !task.running)
                continue;
            NSRunningApplication *app = [NSRunningApplication
                runningApplicationWithProcessIdentifier:task.processIdentifier];
            if (app.activationPolicy == NSApplicationActivationPolicyAccessory &&
                companionVisible(task.processIdentifier))
                requestedQuit = [app terminate];
        }
        if (task.running || !requestedQuit || task.terminationStatus != 0) {
            if (task.running)
                [task terminate];
            fputs(requestedQuit ? "Pointerkin failed to exit cleanly\n"
                                : "Expected a visible 72 pt companion in a macOS GUI session\n",
                  stderr);
            return 1;
        }
        puts("macOS icons, menu bar app, companion window and quit passed");
    }
    return 0;
}

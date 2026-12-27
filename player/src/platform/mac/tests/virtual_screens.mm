// Nur zum Testen: legt zusätzliche virtuelle Bildschirme mit 1024 x 600 an, bis das Programm endet. virtual_screens [ANZAHL]
// Benutzt eine nicht dokumentierte Klasse von macOS. Gehört nicht ins Paket.
#import <AppKit/AppKit.h>
#include <cstdio>
#include <cstdlib>

@interface CGVirtualDisplayDescriptor : NSObject
@property(retain) dispatch_queue_t queue;
@property(retain) NSString* name;
@property unsigned int maxPixelsWide, maxPixelsHigh, vendorID, productID, serialNum;
@property CGSize sizeInMillimeters;
@end
@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned int)w height:(unsigned int)h refreshRate:(double)r;
@end
@interface CGVirtualDisplaySettings : NSObject
@property unsigned int hiDPI;
@property(retain) NSArray* modes;
@end
@interface CGVirtualDisplay : NSObject
@property(readonly) unsigned int displayID;
- (instancetype)initWithDescriptor:(id)d;
- (BOOL)applySettings:(id)s;
@end

int main(int argc, char** argv)
{
    @autoreleasepool {
        Class D = NSClassFromString(@"CGVirtualDisplayDescriptor"), M = NSClassFromString(@"CGVirtualDisplayMode"), S = NSClassFromString(@"CGVirtualDisplaySettings"), V = NSClassFromString(@"CGVirtualDisplay");
        if (!D || !M || !S || !V) { puts("not available"); return 1; }
        NSMutableArray* all = [NSMutableArray array];
        for (int i = 0; i < (argc > 1 ? atoi(argv[1]) : 2); i++) {
            CGVirtualDisplayDescriptor* d = [D new];
            d.queue = dispatch_get_main_queue(); d.name = [NSString stringWithFormat:@"Test %d", i + 1];
            d.maxPixelsWide = 1024; d.maxPixelsHigh = 600; d.sizeInMillimeters = CGSizeMake(154, 86);
            d.vendorID = 0x1234; d.productID = 0x5600 + (unsigned)i; d.serialNum = 1 + (unsigned)i;
            CGVirtualDisplay* v = [[V alloc] initWithDescriptor:d];
            CGVirtualDisplaySettings* s = [S new];
            s.hiDPI = 0; s.modes = @[[[M alloc] initWithWidth:1024 height:600 refreshRate:60]];
            if (!v || ![v applySettings:s]) { puts("macOS made no virtual screen"); return 1; }
            printf("screen %u\n", v.displayID);
            [all addObject:v];
        }
        // neue Bildschirme können gespiegelt sein: erweitern und rechts neben den ersten legen
        [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1.5]];
        CGDisplayConfigRef c;
        if (!getenv("KEEP_MIRROR") && CGBeginDisplayConfiguration(&c) == kCGErrorSuccess) {
            CGDirectDisplayID on[16];
            uint32_t n = 0;
            CGGetOnlineDisplayList(16, on, &n);
            for (uint32_t i = 0; i < n; i++) CGConfigureDisplayMirrorOfDisplay(c, on[i], kCGNullDirectDisplay);
            printf("extended: %d\n", CGCompleteDisplayConfiguration(c, kCGConfigureForSession));
            for (id v in all) { const CGDirectDisplayID i = [v displayID]; const CGRect b = CGDisplayBounds(i); printf("%u: online %d active %d asleep %d mirrored %d, %.0f x %.0f\n", i, (int)CGDisplayIsOnline(i), (int)CGDisplayIsActive(i), (int)CGDisplayIsAsleep(i), (int)CGDisplayIsInMirrorSet(i), b.size.width, b.size.height); }
        }
        fflush(stdout);
        [[NSRunLoop mainRunLoop] addPort:[NSMachPort port] forMode:NSDefaultRunLoopMode];
        while (all.count) [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate distantFuture]];
    }
    return 0;
}

#import <Cocoa/Cocoa.h>

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <string>

#include "panobeauty/image/image.h"
#include "panobeauty/studio/studio_app.h"

using panobeauty::PanKey;
using panobeauty::studio::StudioApp;
using panobeauty::studio::StudioMode;

static NSString* pb_nsstring(const std::string& text) {
  NSString* value = [NSString stringWithUTF8String:text.c_str()];
  return value != nil ? value : @"";
}

@interface PBStudioView : NSView {
  StudioApp* _app;
  NSTimer* _timer;
  CFTimeInterval _lastTick;
  CFTimeInterval _lastMouseTime;
  BOOL _hasLastMouse;
}
@end

@implementation PBStudioView

- (instancetype)initWithFrame:(NSRect)frame {
  self = [super initWithFrame:frame];
  if (self != nil) {
    _app = new StudioApp(1280, 720);
    _lastTick = CACurrentMediaTime();
    _lastMouseTime = 0.0;
    _hasLastMouse = NO;
    __weak PBStudioView* weakSelf = self;
    _timer = [NSTimer scheduledTimerWithTimeInterval:(1.0 / 60.0)
                                             repeats:YES
                                               block:^(NSTimer* timer) {
                                                 (void)timer;
                                                 PBStudioView* strongSelf = weakSelf;
                                                 if (strongSelf != nil) {
                                                   [strongSelf tick];
                                                 }
                                               }];
  }
  return self;
}

- (void)dealloc {
  [_timer invalidate];
  delete _app;
}

- (BOOL)isFlipped {
  return YES;
}

- (BOOL)acceptsFirstResponder {
  return YES;
}

- (BOOL)isOpaque {
  return YES;
}

- (void)tick {
  const CFTimeInterval now = CACurrentMediaTime();
  double dt = now - _lastTick;
  _lastTick = now;
  if (dt > 0.25) {
    dt = 0.25;
  }
  _app->update(dt);
  _app->render();
  if (self.window != nil) {
    [self.window setTitle:pb_nsstring(_app->status())];
  }
  [self setNeedsDisplay:YES];
}

- (void)drawRect:(NSRect)dirtyRect {
  (void)dirtyRect;
  const panobeauty::Image& frame = _app->frame();
  CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
  CGDataProviderRef provider =
      CGDataProviderCreateWithData(nullptr, frame.data(), frame.size_bytes(), nullptr);
  CGImageRef cgImage = CGImageCreate(
      static_cast<size_t>(frame.width()), static_cast<size_t>(frame.height()), 8, 32,
      static_cast<size_t>(frame.width()) * 4, colorSpace,
      static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Big | kCGImageAlphaNoneSkipLast), provider,
      nullptr, false, kCGRenderingIntentDefault);
  if (cgImage != nullptr) {
    NSImage* image = [[NSImage alloc]
        initWithCGImage:cgImage
                   size:NSMakeSize(static_cast<CGFloat>(frame.width()),
                                   static_cast<CGFloat>(frame.height()))];
    [image drawInRect:self.bounds
             fromRect:NSZeroRect
            operation:NSCompositingOperationCopy
             fraction:1.0
       respectFlipped:YES
                hints:nil];
    CGImageRelease(cgImage);
  }
  CGDataProviderRelease(provider);
  CGColorSpaceRelease(colorSpace);
}

- (NSPoint)pb_point:(NSEvent*)event {
  return [self convertPoint:event.locationInWindow fromView:nil];
}

- (void)mouseDown:(NSEvent*)event {
  const NSPoint p = [self pb_point:event];
  _hasLastMouse = NO;
  _app->pointer_down(static_cast<double>(p.x), static_cast<double>(p.y));
}

- (void)mouseDragged:(NSEvent*)event {
  const NSPoint p = [self pb_point:event];
  double dt = _hasLastMouse ? (static_cast<double>(event.timestamp) - _lastMouseTime) : 0.0;
  if (dt < 0.0) {
    dt = 0.0;
  }
  if (dt > 0.25) {
    dt = 0.25;
  }
  _lastMouseTime = static_cast<double>(event.timestamp);
  _hasLastMouse = YES;
  _app->pointer_move(static_cast<double>(p.x), static_cast<double>(p.y), dt);
}

- (void)mouseUp:(NSEvent*)event {
  (void)event;
  _hasLastMouse = NO;
  _app->pointer_up();
}

- (void)scrollWheel:(NSEvent*)event {
  const double delta = static_cast<double>([event scrollingDeltaY]);
  _app->wheel(delta / 20.0);
}

- (void)keyDown:(NSEvent*)event {
  NSString* chars = [event charactersIgnoringModifiers];
  const unichar c = [chars length] > 0 ? [chars characterAtIndex:0] : 0;
  switch ([event keyCode]) {
    case 123:
      _app->set_pan_key(PanKey::Left, true);
      break;
    case 124:
      _app->set_pan_key(PanKey::Right, true);
      break;
    case 125:
      _app->set_pan_key(PanKey::Down, true);
      break;
    case 126:
      _app->set_pan_key(PanKey::Up, true);
      break;
    default:
      if (c == '1') {
        _app->set_mode(StudioMode::Panorama);
      } else if (c == '2') {
        _app->set_mode(StudioMode::Beauty);
      } else if (c == ' ') {
        _app->toggle_compare();
      } else if (c == 's' || c == 'S') {
        const std::filesystem::path target =
            std::filesystem::current_path() / "panobeauty_screenshot.png";
        _app->save_screenshot(target.string());
      } else {
        [super keyDown:event];
      }
      break;
  }
}

- (void)keyUp:(NSEvent*)event {
  switch ([event keyCode]) {
    case 123:
      _app->set_pan_key(PanKey::Left, false);
      break;
    case 124:
      _app->set_pan_key(PanKey::Right, false);
      break;
    case 125:
      _app->set_pan_key(PanKey::Down, false);
      break;
    case 126:
      _app->set_pan_key(PanKey::Up, false);
      break;
    default:
      [super keyUp:event];
      break;
  }
}

- (BOOL)resignFirstResponder {
  _app->clear_pan_keys();
  return [super resignFirstResponder];
}

@end

@interface PBAppDelegate : NSObject <NSApplicationDelegate>
@end

@implementation PBAppDelegate
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
  (void)sender;
  return YES;
}
@end

static PBAppDelegate* g_pb_delegate = nil;

int main(int argc, const char** argv) {
  (void)argc;
  (void)argv;
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

    g_pb_delegate = [[PBAppDelegate alloc] init];
    [NSApp setDelegate:g_pb_delegate];

    NSMenu* menuBar = [[NSMenu alloc] init];
    NSMenuItem* appItem = [[NSMenuItem alloc] init];
    [menuBar addItem:appItem];
    NSMenu* appMenu = [[NSMenu alloc] init];
    NSString* quitTitle = [@"Quit " stringByAppendingString:[[NSProcessInfo processInfo] processName]];
    NSMenuItem* quitItem = [[NSMenuItem alloc] initWithTitle:quitTitle
                                                      action:@selector(terminate:)
                                               keyEquivalent:@"q"];
    [appMenu addItem:quitItem];
    [appItem setSubmenu:appMenu];
    [NSApp setMainMenu:menuBar];

    const NSRect rect = NSMakeRect(0.0, 0.0, 1280.0, 720.0);
    NSWindow* window = [[NSWindow alloc]
        initWithContentRect:rect
                  styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                             NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                    backing:NSBackingStoreBuffered
                      defer:NO];
    [window setTitle:@"panobeauty studio"];
    PBStudioView* view = [[PBStudioView alloc] initWithFrame:rect];
    [window setContentView:view];
    [window center];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:view];
    [NSApp activateIgnoringOtherApps:YES];
    [NSApp run];
  }
  return 0;
}
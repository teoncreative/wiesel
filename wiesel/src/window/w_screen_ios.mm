//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

@interface WieselScreen : NSObject
@property(nonatomic) void (*draw)();
@property(nonatomic) CADisplayLink* link;
@end

@implementation WieselScreen {
  BOOL _drawing;
}
- (void)tick:(CADisplayLink*)link {
  // A message of the system over the game lets the screen go on inside of a
  // frame.
  if (self.draw && !_drawing) {
    _drawing = YES;
    self.draw();
    _drawing = NO;
  }
}
@end

namespace wiesel {

static WieselScreen* Screen() {
  static WieselScreen* screen = nil;
  if (!screen) {
    screen = [[WieselScreen alloc] init];
    screen.link = [CADisplayLink displayLinkWithTarget:screen
                                              selector:@selector(tick:)];
    [screen.link addToRunLoop:NSRunLoop.mainRunLoop
                      forMode:NSRunLoopCommonModes];
  }
  return screen;
}

// Calls `draw` for every picture the screen shows, and not in the background.
void DrawFramesIos(void (*draw)()) {
  Screen().draw = draw;
}

// The screen of a phone shows 60 pictures a second until somebody asks for
// more, or any rate it finds right.
void SetScreenRateIos(float frames_per_second) {
  const float most = UIScreen.mainScreen.maximumFramesPerSecond;
  const float rate =
      frames_per_second > 0 ? MIN(frames_per_second, most) : most;
  Screen().link.preferredFrameRateRange =
      CAFrameRateRangeMake(MIN(rate, 60), rate, rate);
}

}  // namespace wiesel

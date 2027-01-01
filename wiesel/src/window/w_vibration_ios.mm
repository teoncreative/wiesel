//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#import <CoreHaptics/CoreHaptics.h>

#include <algorithm>

namespace wiesel {

// An iPad has nothing to vibrate with.
bool CanVibrateIos() {
  static const bool can =
      CHHapticEngine.capabilitiesForHardware.supportsHaptics;
  return can;
}

// TOCHECK: nobody has felt it yet.
void VibrateIos(float low, float high, float seconds) {
  static CHHapticEngine* engine = nil;
  static id<CHHapticPatternPlayer> player = nil;
  if (!CanVibrateIos()) {
    return;
  }
  [player stopAtTime:CHHapticTimeImmediate error:nil];
  player = nil;
  const float strength = std::min(std::max(low, high), 1.0f);
  if (strength <= 0.0f || seconds <= 0.0f) {
    return;
  }
  if (!engine) {
    engine = [[CHHapticEngine alloc] initAndReturnError:nil];
    // Otherwise it takes part in our sound.
    engine.playsHapticsOnly = YES;
  }
  // The system stops it in the background, and when it likes. Starting one
  // that runs does nothing.
  if (![engine startAndReturnError:nil]) {
    engine = nil;
    return;
  }
  constexpr float kTapSeconds = 0.06f;
  NSArray<CHHapticEventParameter*>* parameters = @[
    [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticIntensity
                      value:strength],
    [[CHHapticEventParameter alloc]
        initWithParameterID:CHHapticEventParameterIDHapticSharpness
                      value:high / (low + high)]
  ];
  CHHapticEvent* event =
      seconds < kTapSeconds
          ? [[CHHapticEvent alloc]
                initWithEventType:CHHapticEventTypeHapticTransient
                       parameters:parameters
                     relativeTime:0]
          : [[CHHapticEvent alloc]
                initWithEventType:CHHapticEventTypeHapticContinuous
                       parameters:parameters
                     relativeTime:0
                         duration:seconds];
  CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ]
                                                          parameters:@[]
                                                               error:nil];
  player = [engine createPlayerWithPattern:pattern error:nil];
  [player startAtTime:CHHapticTimeImmediate error:nil];
}

}  // namespace wiesel

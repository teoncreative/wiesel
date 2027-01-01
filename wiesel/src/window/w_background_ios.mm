//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#import <UIKit/UIKit.h>

namespace wiesel {

// An app stops running moments after it went to the background. This asks for
// a little more, in which its threads can send what is waiting.
void KeepRunningInBackgroundIos(float seconds) {
  UIApplication* app = UIApplication.sharedApplication;
  __block UIBackgroundTaskIdentifier task = UIBackgroundTaskInvalid;
  void (^end)() = ^{
    if (task != UIBackgroundTaskInvalid) {
      [app endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    }
  };
  task = [app beginBackgroundTaskWithName:@"Send what is waiting"
                        expirationHandler:end];
  dispatch_after(
      dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(
                                           seconds * NSEC_PER_SEC)),
      // Not the main one, which may be standing still by then.
      dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), end);
}

}  // namespace wiesel

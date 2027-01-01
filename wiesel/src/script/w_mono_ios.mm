//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#import <Foundation/Foundation.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

// What Mono's class library for iOS expects of the program it runs in. Names
// and signatures are the ones of Xamarin. What they return is freed by the
// class library.

namespace {

NSData* ReadZone(NSString* name) {
  for (NSString* folder in @[
         @"/var/db/timezone/zoneinfo", @"/usr/share/zoneinfo"
       ]) {
    NSData* data = [NSData
        dataWithContentsOfFile:[folder stringByAppendingPathComponent:name]];
    if (data.length > 0) {
      return data;
    }
  }
  return nil;
}

// A zone file (TZif) that only knows the difference to UTC there is now.
NSData* MakeZone(NSTimeZone* zone) {
  const auto offset = static_cast<uint32_t>(zone.secondsFromGMT);
  const uint8_t content[] = {
      'T', 'Z', 'i', 'f', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      // Six counts: one kind of time, and the four letters of its name
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 4,
      static_cast<uint8_t>(offset >> 24), static_cast<uint8_t>(offset >> 16),
      static_cast<uint8_t>(offset >> 8), static_cast<uint8_t>(offset),
      0, 0,  // no daylight saving, the name starts at 0
      'L', 'O', 'C', 0};
  return [NSData dataWithBytes:content length:sizeof(content)];
}

}  // namespace

extern "C" {

char* xamarin_timezone_get_local_name() {
  return strdup(NSTimeZone.localTimeZone.name.UTF8String);
}

// Null asks for the local zone.
void* xamarin_timezone_get_data(const char* name, uint32_t* size) {
  @autoreleasepool {
    NSTimeZone* zone =
        name ? [NSTimeZone timeZoneWithName:[NSString stringWithUTF8String:name]]
             : NSTimeZone.localTimeZone;
    *size = 0;
    if (!zone) {
      return nullptr;
    }
    NSData* data = zone.data;
    if (data.length == 0) {
      data = ReadZone(zone.name) ?: MakeZone(zone);
    }
    void* copy = std::malloc(data.length);
    std::memcpy(copy, data.bytes, data.length);
    *size = static_cast<uint32_t>(data.length);
    return copy;
  }
}

char** xamarin_timezone_get_names(uint32_t* count) {
  @autoreleasepool {
    NSArray<NSString*>* names = NSTimeZone.knownTimeZoneNames;
    *count = static_cast<uint32_t>(names.count);
    auto** copies = static_cast<char**>(std::malloc(names.count * sizeof(char*)));
    for (NSUInteger i = 0; i < names.count; i++) {
      copies[i] = strdup(names[i].UTF8String);
    }
    return copies;
  }
}

char* xamarin_get_locale_country_code() {
  NSString* code = NSLocale.currentLocale.countryCode;
  return strdup(code.length > 0 ? code.UTF8String : "US");
}

// `folder` is a value of NSSearchPathDirectory.
char* xamarin_GetFolderPath(int folder) {
  @autoreleasepool {
    NSString* path = NSSearchPathForDirectoriesInDomains(
                         static_cast<NSSearchPathDirectory>(folder),
                         NSUserDomainMask, YES)
                         .firstObject;
    return strdup(path ? path.UTF8String : "");
  }
}

// Console.WriteLine
void xamarin_log(const unichar* text) {
  @autoreleasepool {
    size_t length = 0;
    while (text[length] != 0) {
      length++;
    }
    NSLog(@"%@", [NSString stringWithCharacters:text length:length]);
  }
}

// Wakes the connection of old phones.
void xamarin_start_wwan(const char* uri) {
}

}  // extern "C"

namespace wiesel {

// They are looked up by name at run time. Without somebody who mentions them
// the linker would leave them out.
const void* const* MonoFunctionsIos() {
  static const void* const functions[] = {
      reinterpret_cast<const void*>(&xamarin_timezone_get_local_name),
      reinterpret_cast<const void*>(&xamarin_timezone_get_data),
      reinterpret_cast<const void*>(&xamarin_timezone_get_names),
      reinterpret_cast<const void*>(&xamarin_get_locale_country_code),
      reinterpret_cast<const void*>(&xamarin_GetFolderPath),
      reinterpret_cast<const void*>(&xamarin_log),
      reinterpret_cast<const void*>(&xamarin_start_wwan),
      nullptr};
  return functions;
}

}  // namespace wiesel

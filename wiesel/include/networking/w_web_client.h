//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include "w_pch.h"

namespace wiesel {

// An http, https, ws or wss address taken apart.
struct WebAddress {
  static std::optional<WebAddress> Parse(std::string_view text);

  // For the Host header, with the port when it is not the usual one.
  WIESEL_GETTER_FN std::string HostHeader() const;

  bool secure = false;
  std::string host;  // an IPv6 address without its brackets
  uint16_t port = 0;
  std::string path = "/";
};

struct HttpResponse {
  int status = 0;
  std::string body;
};

enum class HttpParse { kIncomplete, kDone, kBroken };

// `ended` says that the server closed the connection, which is how a response
// without a length ends.
HttpParse ParseHttpResponse(std::string_view raw, bool ended,
                            HttpResponse& out);

// Another thread sets it to end a wait early.
using CancelFlag = std::atomic<bool>;

// Posts JSON and waits for the answer, so never from the main thread. Empty
// with `error` filled in when there was no answer at all.
std::optional<HttpResponse> HttpPostJson(const std::string& url,
                                         const std::string& json,
                                         std::chrono::milliseconds timeout,
                                         std::string& error,
                                         const CancelFlag* cancel = nullptr);

enum class WebSocketOpcode : uint8_t {
  kContinuation = 0x0,
  kText = 0x1,
  kBinary = 0x2,
  kClose = 0x8,
  kPing = 0x9,
  kPong = 0xA,
};

// One client frame. Clients have to mask what they send.
std::string EncodeWebSocketFrame(WebSocketOpcode opcode,
                                 std::string_view payload,
                                 const std::array<uint8_t, 4>& mask);

// Puts the frames of a server together, however the bytes arrive.
class WebSocketReader {
 public:
  enum class Event { kNone, kMessage, kPing, kClose, kBroken };

  static constexpr size_t kMaxMessage = 1024 * 1024;

  void Feed(std::string_view bytes) { buffer_.append(bytes); }

  // The next thing that arrived in full, kNone when more bytes are needed.
  Event Next(std::string& payload);

 private:
  std::string buffer_;
  std::string message_;
  bool in_message_ = false;
};

class WebStream;

// A WebSocket for one thread, which it may block. Certificates are checked
// against the system's, or the file SSL_CERT_FILE names.
class WebSocket {
 public:
  enum class Status { kMessage, kNothing, kClosed };

  WebSocket();
  ~WebSocket();

  // `cancel` has to outlive the connection.
  bool Connect(const std::string& url, std::chrono::milliseconds timeout,
               std::string& error, const CancelFlag* cancel = nullptr);
  // False when the connection is gone.
  bool Send(std::string_view text);
  // Waits up to `wait` for a message. Answers pings on the way.
  Status Receive(std::string& text, std::chrono::milliseconds wait);
  void Close();

  WIESEL_GETTER_FN bool is_open() const { return stream_ != nullptr; }

  // When the server last sent anything, its pings included.
  WIESEL_GETTER_FN std::chrono::steady_clock::time_point last_heard() const {
    return last_heard_;
  }

 private:
  bool SendFrame(WebSocketOpcode opcode, std::string_view payload);

  std::unique_ptr<WebStream> stream_;
  WebSocketReader reader_;
  std::chrono::steady_clock::time_point last_heard_;
};

}  // namespace wiesel

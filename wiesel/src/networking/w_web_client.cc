//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_web_client.h"

#ifdef _WIN32
#include <winsock2.h>
#else
#include <poll.h>
#include <signal.h>
#endif

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <charconv>

#include "util/w_logger.h"
#include "util/w_random.h"

namespace wiesel {

namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t kMaxResponse = 256 * 1024;
constexpr std::chrono::seconds kSendTimeout{10};
// how late a wait may notice that it was canceled
constexpr std::chrono::milliseconds kCancelTick{50};
constexpr const char* kConnectionFailed = "connection failed";

std::string Lowercase(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

std::string_view Trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
    text.remove_suffix(1);
  }
  return text;
}

// The value of a header, by its lowercase name.
std::optional<std::string> FindHeader(std::string_view head,
                                      std::string_view name) {
  size_t start = head.find("\r\n");
  while (start != std::string_view::npos) {
    start += 2;
    size_t end = head.find("\r\n", start);
    std::string_view line = head.substr(start, end - start);
    size_t colon = line.find(':');
    if (colon != std::string_view::npos &&
        Lowercase(line.substr(0, colon)) == name) {
      return std::string(Trim(line.substr(colon + 1)));
    }
    start = end;
  }
  return std::nullopt;
}

template <typename T>
bool ParseNumber(std::string_view text, T& out, int base = 10) {
  auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), out, base);
  return error == std::errc() && end == text.data() + text.size();
}

HttpParse ParseChunks(std::string_view rest, std::string& body) {
  body.clear();
  while (true) {
    size_t line = rest.find("\r\n");
    if (line == std::string_view::npos) {
      return HttpParse::kIncomplete;
    }
    std::string_view size_text = rest.substr(0, line);
    size_t size = 0;
    if (!ParseNumber(Trim(size_text.substr(0, size_text.find(';'))), size,
                     16) ||
        size > kMaxResponse) {
      return HttpParse::kBroken;
    }
    rest.remove_prefix(line + 2);
    if (size == 0) {
      return HttpParse::kDone;
    }
    if (rest.size() < size + 2) {
      return HttpParse::kIncomplete;
    }
    body.append(rest.substr(0, size));
    rest.remove_prefix(size + 2);
  }
}

std::string Base64(const unsigned char* data, size_t size) {
  std::string out(4 * ((size + 2) / 3), '\0');
  EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data,
                  static_cast<int>(size));
  return out;
}

// What a server has to answer to prove that it speaks WebSocket.
std::string AcceptFor(const std::string& key) {
  std::string text = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int size = 0;
  EVP_Digest(text.data(), text.size(), digest, &size, EVP_sha1(), nullptr);
  return Base64(digest, size);
}

std::string LastTlsError(BIO* bio) {
  SSL* ssl = nullptr;
  BIO_get_ssl(bio, &ssl);
  if (ssl != nullptr) {
    long verdict = SSL_get_verify_result(ssl);
    if (verdict != X509_V_OK) {
      return std::string("certificate refused: ") +
             X509_verify_cert_error_string(verdict);
    }
  }
  const char* reason = ERR_reason_error_string(ERR_peek_last_error());
  return reason != nullptr ? reason : kConnectionFailed;
}

// Null when OpenSSL cannot work here, as without random numbers.
SSL_CTX* TlsContext() {
  static SSL_CTX* context = []() -> SSL_CTX* {
    SSL_CTX* created = SSL_CTX_new(TLS_client_method());
    if (created == nullptr) {
      const char* reason = ERR_reason_error_string(ERR_peek_last_error());
      LOG_ERROR("No secure connections: {}",
                reason != nullptr ? reason : "no reason given");
      return nullptr;
    }
    SSL_CTX_set_min_proto_version(created, TLS1_2_VERSION);
    SSL_CTX_set_verify(created, SSL_VERIFY_PEER, nullptr);
    SSL_CTX_set_default_verify_paths(created);
#ifdef _WIN32
    SSL_CTX_load_verify_store(created, "org.openssl.winstore://");
#else
    // a game brings the OpenSSL of the machine it was built on, whose default
    // place may not be the one here
    for (const char* bundle : {"/etc/ssl/certs/ca-certificates.crt",
                               "/etc/pki/tls/certs/ca-bundle.crt"}) {
      if (std::filesystem::exists(bundle)) {
        SSL_CTX_load_verify_file(created, bundle);
        break;
      }
    }
#endif
    ERR_clear_error();
    return created;
  }();
  return context;
}

}  // namespace

// A TCP connection, with TLS on top for secure addresses.
class WebStream {
 public:
  static std::unique_ptr<WebStream> Open(const WebAddress& address,
                                         Clock::time_point deadline,
                                         std::string& error,
                                         const CancelFlag* cancel) {
#ifndef _WIN32
    // a write to a connection the server closed has to fail, not end the game
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
#endif
    // half of the time for whatever the name resolves to, the rest for IPv4
    // alone, since a broken IPv6 network looks like silence
    Clock::time_point halfway = Clock::now() + (deadline - Clock::now()) / 2;
    auto stream = Try(address, BIO_FAMILY_IPANY, halfway, error, cancel);
    if (stream == nullptr &&
        (Clock::now() >= halfway || error == kConnectionFailed)) {
      stream = Try(address, BIO_FAMILY_IPV4, deadline, error, cancel);
    }
    return stream;
  }

  WebStream(BIO* bio, const CancelFlag* cancel) : bio_(bio), cancel_(cancel) {}

  ~WebStream() { BIO_free_all(bio_); }

  WebStream(const WebStream&) = delete;

  // Bytes read, 0 when none came in time, -1 when the connection is over.
  int Read(char* out, size_t size, Clock::time_point deadline) {
    while (true) {
      ERR_clear_error();
      int count = BIO_read(bio_, out, static_cast<int>(size));
      if (count > 0) {
        return count;
      }
      if (!BIO_should_retry(bio_)) {
        return -1;
      }
      if (!Wait(deadline)) {
        return 0;
      }
    }
  }

  bool Write(std::string_view data, Clock::time_point deadline) {
    while (!data.empty()) {
      ERR_clear_error();
      int count = BIO_write(bio_, data.data(), static_cast<int>(data.size()));
      if (count > 0) {
        data.remove_prefix(static_cast<size_t>(count));
      } else if (!BIO_should_retry(bio_) || !Wait(deadline)) {
        return false;
      }
    }
    return true;
  }

 private:
  static std::unique_ptr<WebStream> Try(const WebAddress& address, int family,
                                        Clock::time_point deadline,
                                        std::string& error,
                                        const CancelFlag* cancel) {
    if (address.secure && TlsContext() == nullptr) {
      error = "no secure connections on this computer";
      return nullptr;
    }
    BIO* bio = address.secure ? BIO_new_ssl_connect(TlsContext())
                              : BIO_new(BIO_s_connect());
    auto stream = std::make_unique<WebStream>(bio, cancel);
    bool is_v6 = address.host.find(':') != std::string::npos;
    BIO_set_conn_hostname(
        bio, (is_v6 ? "[" + address.host + "]" : address.host).c_str());
    BIO_set_conn_port(bio, std::to_string(address.port).c_str());
    BIO_set_conn_ip_family(bio, family);
    BIO_set_nbio(bio, 1);
    if (address.secure) {
      SSL* ssl = nullptr;
      BIO_get_ssl(bio, &ssl);
      X509_VERIFY_PARAM* checks = SSL_get0_param(ssl);
      if (X509_VERIFY_PARAM_set1_ip_asc(checks, address.host.c_str()) != 1) {
        SSL_set_tlsext_host_name(ssl, address.host.c_str());
        if (X509_VERIFY_PARAM_set1_host(checks, address.host.c_str(), 0) != 1) {
          error = "not a host name";
          return nullptr;
        }
      }
    }
    while (true) {
      ERR_clear_error();
      if (BIO_do_connect(bio) > 0) {
        return stream;
      }
      if (!BIO_should_retry(bio)) {
        error = LastTlsError(bio);
        return nullptr;
      }
      bool failed = false;
      if (!(BIO_should_io_special(bio)
                ? stream->WaitForConnection(deadline, failed)
                : stream->Wait(deadline))) {
        error = failed ? kConnectionFailed : "no answer in time";
        return nullptr;
      }
    }
  }

  // Until the socket is connected or OpenSSL can tell why it is not. Asked any
  // earlier it does not return before that, and on Windows it misses a refused
  // connection and never returns.
  bool WaitForConnection(Clock::time_point deadline, bool& failed) {
    while (Wait(deadline)) {
      if (events_ != 0) {
#ifdef _WIN32
        failed = (events_ & (POLLERR | POLLHUP | POLLNVAL)) != 0;
#endif
        return !failed;
      }
    }
    return false;
  }

  // Until it is worth trying again, false at the deadline.
  bool Wait(Clock::time_point deadline) {
    events_ = 0;
    auto left =
        std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    if (left.count() <= 0 || (cancel_ != nullptr && cancel_->load())) {
      return false;
    }
    left = std::min(left, kCancelTick);
    int fd = -1;
    if (BIO_get_fd(bio_, &fd) < 0 || fd < 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      return true;
    }
    pollfd entry{};
    entry.fd = static_cast<decltype(entry.fd)>(fd);
    entry.events = BIO_should_read(bio_) ? POLLIN : POLLOUT;
#ifdef _WIN32
    WSAPoll(&entry, 1, static_cast<INT>(left.count()));
#else
    poll(&entry, 1, static_cast<int>(left.count()));
#endif
    events_ = entry.revents;
    return true;
  }

  BIO* bio_;
  const CancelFlag* cancel_;
  int events_ = 0;  // what the last wait saw on the socket
};

std::optional<WebAddress> WebAddress::Parse(std::string_view text) {
  WebAddress out;
  size_t scheme_end = text.find("://");
  if (scheme_end == std::string_view::npos) {
    return std::nullopt;
  }
  std::string scheme = Lowercase(text.substr(0, scheme_end));
  if (scheme == "https" || scheme == "wss") {
    out.secure = true;
  } else if (scheme != "http" && scheme != "ws") {
    return std::nullopt;
  }
  text.remove_prefix(scheme_end + 3);
  size_t path = text.find_first_of("/?#");
  std::string_view host = text.substr(0, path);
  if (path != std::string_view::npos) {
    std::string_view rest = text.substr(path, text.find('#') - path);
    out.path =
        rest.starts_with('/') ? std::string(rest) : "/" + std::string(rest);
  }
  // nothing that could end up as another line of the request
  bool clean = std::ranges::none_of(text, [](unsigned char c) {
    return c <= ' ' || c == 0x7F || c == '@' || c == '\\';
  });
  if (!clean) {
    return std::nullopt;
  }

  std::string_view port;
  if (host.starts_with('[')) {
    size_t close = host.find(']');
    if (close == std::string_view::npos) {
      return std::nullopt;
    }
    port = host.substr(close + 1);
    host = host.substr(1, close - 1);
    if (!port.empty() && !port.starts_with(':')) {
      return std::nullopt;
    }
  } else if (size_t colon = host.find(':'); colon != std::string_view::npos) {
    port = host.substr(colon);
    host = host.substr(0, colon);
  }
  out.host = Lowercase(host);
  out.port = out.secure ? 443 : 80;
  if (!port.empty() && !ParseNumber(port.substr(1), out.port)) {
    return std::nullopt;
  }
  if (out.host.empty() || out.port == 0) {
    return std::nullopt;
  }
  return out;
}

std::string WebAddress::HostHeader() const {
  std::string out =
      host.find(':') != std::string::npos ? "[" + host + "]" : host;
  if (port != (secure ? 443 : 80)) {
    out += ":" + std::to_string(port);
  }
  return out;
}

HttpParse ParseHttpResponse(std::string_view raw, bool ended,
                            HttpResponse& out) {
  size_t head_end = raw.find("\r\n\r\n");
  if (head_end == std::string_view::npos) {
    return ended || raw.size() > kMaxResponse ? HttpParse::kBroken
                                              : HttpParse::kIncomplete;
  }
  std::string_view head = raw.substr(0, head_end);
  std::string_view rest = raw.substr(head_end + 4);
  if (!head.starts_with("HTTP/1.") || head.size() < 12 ||
      !ParseNumber(head.substr(9, 3), out.status)) {
    return HttpParse::kBroken;
  }
  if (out.status < 200 || out.status == 204 || out.status == 304) {
    out.body.clear();
    return HttpParse::kDone;
  }
  HttpParse result = HttpParse::kIncomplete;
  if (auto encoding = FindHeader(head, "transfer-encoding")) {
    if (Lowercase(*encoding) != "chunked") {
      return HttpParse::kBroken;
    }
    result = ParseChunks(rest, out.body);
  } else if (auto length = FindHeader(head, "content-length")) {
    size_t size = 0;
    if (!ParseNumber(std::string_view(*length), size) || size > kMaxResponse) {
      return HttpParse::kBroken;
    }
    if (rest.size() >= size) {
      out.body = rest.substr(0, size);
      result = HttpParse::kDone;
    }
  } else if (ended) {
    out.body = rest;
    return HttpParse::kDone;
  }
  // it hung up in the middle
  return result == HttpParse::kIncomplete && ended ? HttpParse::kBroken
                                                   : result;
}

std::optional<HttpResponse> HttpPostJson(const std::string& url,
                                         const std::string& json,
                                         std::chrono::milliseconds timeout,
                                         std::string& error,
                                         const CancelFlag* cancel) {
  auto address = WebAddress::Parse(url);
  if (!address) {
    error = "not a web address: " + url;
    return std::nullopt;
  }
  Clock::time_point deadline = Clock::now() + timeout;
  auto stream = WebStream::Open(*address, deadline, error, cancel);
  if (stream == nullptr) {
    return std::nullopt;
  }
  std::string request = "POST " + address->path +
                        " HTTP/1.1\r\nHost: " + address->HostHeader() +
                        "\r\nUser-Agent: wiesel\r\nConnection: close\r\n"
                        "Content-Type: application/json\r\nContent-Length: " +
                        std::to_string(json.size()) + "\r\n\r\n" + json;
  if (!stream->Write(request, deadline)) {
    error = "the connection broke";
    return std::nullopt;
  }
  std::string raw;
  HttpResponse response;
  while (true) {
    char chunk[4096];
    int count = stream->Read(chunk, sizeof(chunk), deadline);
    if (count == 0) {
      error = "no answer in time";
      return std::nullopt;
    }
    if (count > 0) {
      raw.append(chunk, static_cast<size_t>(count));
    }
    HttpParse state = ParseHttpResponse(raw, count < 0, response);
    if (state == HttpParse::kDone) {
      return response;
    }
    if (state == HttpParse::kBroken || raw.size() > 2 * kMaxResponse) {
      error = "not a usable answer";
      return std::nullopt;
    }
  }
}

std::string EncodeWebSocketFrame(WebSocketOpcode opcode,
                                 std::string_view payload,
                                 const std::array<uint8_t, 4>& mask) {
  constexpr uint8_t kFinal = 0x80;
  constexpr uint8_t kMasked = 0x80;
  std::string out;
  out.reserve(payload.size() + 14);
  out.push_back(static_cast<char>(kFinal | static_cast<uint8_t>(opcode)));
  int length_bytes = 0;
  if (payload.size() < 126) {
    out.push_back(static_cast<char>(kMasked | payload.size()));
  } else if (payload.size() <= 0xFFFF) {
    out.push_back(static_cast<char>(kMasked | 126));
    length_bytes = 2;
  } else {
    out.push_back(static_cast<char>(kMasked | 127));
    length_bytes = 8;
  }
  for (int i = length_bytes - 1; i >= 0; i--) {
    out.push_back(
        static_cast<char>(static_cast<uint64_t>(payload.size()) >> (8 * i)));
  }
  out.append(reinterpret_cast<const char*>(mask.data()), mask.size());
  for (size_t i = 0; i < payload.size(); i++) {
    out.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
  }
  return out;
}

WebSocketReader::Event WebSocketReader::Next(std::string& payload) {
  while (buffer_.size() >= 2) {
    auto byte = [this](size_t i) {
      return static_cast<uint8_t>(buffer_[i]);
    };
    bool final = (byte(0) & 0x80) != 0;
    auto opcode = static_cast<WebSocketOpcode>(byte(0) & 0x0F);
    bool control = (byte(0) & 0x08) != 0;
    // no extension was agreed on, and servers never mask
    if ((byte(0) & 0x70) != 0 || (byte(1) & 0x80) != 0) {
      return Event::kBroken;
    }
    uint64_t length = byte(1);
    size_t header = 2;
    if (length >= 126) {
      size_t length_bytes = length == 126 ? 2 : 8;
      header += length_bytes;
      if (buffer_.size() < header) {
        return Event::kNone;
      }
      length = 0;
      for (size_t i = 2; i < header; i++) {
        length = length << 8 | byte(i);
      }
    }
    if ((control && (!final || length > 125)) || length > kMaxMessage) {
      return Event::kBroken;
    }
    if (buffer_.size() < header + length) {
      return Event::kNone;
    }
    std::string data = buffer_.substr(header, length);
    buffer_.erase(0, header + length);
    switch (opcode) {
      case WebSocketOpcode::kPong:
        break;
      case WebSocketOpcode::kPing:
        payload = std::move(data);
        return Event::kPing;
      case WebSocketOpcode::kClose:
        payload = std::move(data);
        return Event::kClose;
      case WebSocketOpcode::kText:
      case WebSocketOpcode::kBinary:
      case WebSocketOpcode::kContinuation:
        if ((opcode == WebSocketOpcode::kContinuation) != in_message_ ||
            message_.size() + data.size() > kMaxMessage) {
          return Event::kBroken;
        }
        message_ += data;
        in_message_ = !final;
        if (final) {
          payload = std::exchange(message_, {});
          return Event::kMessage;
        }
        break;
      default:
        return Event::kBroken;
    }
  }
  return Event::kNone;
}

WebSocket::WebSocket() = default;

WebSocket::~WebSocket() {
  Close();
}

bool WebSocket::Connect(const std::string& url,
                        std::chrono::milliseconds timeout, std::string& error,
                        const CancelFlag* cancel) {
  Close();
  reader_ = {};
  auto address = WebAddress::Parse(url);
  if (!address) {
    error = "not a web address: " + url;
    return false;
  }
  Clock::time_point deadline = Clock::now() + timeout;
  auto stream = WebStream::Open(*address, deadline, error, cancel);
  if (stream == nullptr) {
    return false;
  }
  unsigned char nonce[16];
  FillRandom(nonce);
  std::string key = Base64(nonce, sizeof(nonce));
  std::string raw;
  size_t head_end = std::string::npos;
  if (!stream->Write("GET " + address->path +
                         " HTTP/1.1\r\nHost: " + address->HostHeader() +
                         "\r\nUser-Agent: wiesel\r\nUpgrade: websocket\r\n"
                         "Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n"
                         "Sec-WebSocket-Key: " +
                         key + "\r\n\r\n",
                     deadline)) {
    error = "the connection broke";
    return false;
  }
  while (head_end == std::string::npos) {
    char chunk[2048];
    int count = stream->Read(chunk, sizeof(chunk), deadline);
    if (count <= 0 || raw.size() > kMaxResponse) {
      error = count == 0 ? "no answer in time" : "the connection broke";
      return false;
    }
    raw.append(chunk, static_cast<size_t>(count));
    head_end = raw.find("\r\n\r\n");
  }
  std::string_view head = std::string_view(raw).substr(0, head_end);
  if (!head.starts_with("HTTP/1.1 101") ||
      FindHeader(head, "sec-websocket-accept") != AcceptFor(key)) {
    error = "refused: " + std::string(head.substr(0, head.find("\r\n")));
    return false;
  }
  reader_.Feed(std::string_view(raw).substr(head_end + 4));
  stream_ = std::move(stream);
  last_heard_ = Clock::now();
  return true;
}

bool WebSocket::SendFrame(WebSocketOpcode opcode, std::string_view payload) {
  if (stream_ == nullptr) {
    return false;
  }
  std::array<uint8_t, 4> mask{};
  FillRandom(mask);
  if (!stream_->Write(EncodeWebSocketFrame(opcode, payload, mask),
                      Clock::now() + kSendTimeout)) {
    stream_ = nullptr;
    return false;
  }
  return true;
}

bool WebSocket::Send(std::string_view text) {
  return SendFrame(WebSocketOpcode::kText, text);
}

WebSocket::Status WebSocket::Receive(std::string& text,
                                     std::chrono::milliseconds wait) {
  Clock::time_point deadline = Clock::now() + wait;
  while (stream_ != nullptr) {
    std::string payload;
    switch (reader_.Next(payload)) {
      case WebSocketReader::Event::kMessage:
        text = std::move(payload);
        return Status::kMessage;
      case WebSocketReader::Event::kPing:
        SendFrame(WebSocketOpcode::kPong, payload);
        continue;
      case WebSocketReader::Event::kClose:
      case WebSocketReader::Event::kBroken:
        Close();
        return Status::kClosed;
      case WebSocketReader::Event::kNone:
        break;
    }
    char chunk[4096];
    int count = stream_->Read(chunk, sizeof(chunk), deadline);
    if (count == 0) {
      return Status::kNothing;
    }
    if (count < 0) {
      stream_ = nullptr;
      break;
    }
    last_heard_ = Clock::now();
    reader_.Feed({chunk, static_cast<size_t>(count)});
  }
  return Status::kClosed;
}

void WebSocket::Close() {
  if (stream_ != nullptr) {
    SendFrame(WebSocketOpcode::kClose, "\x03\xE8");
    stream_ = nullptr;
  }
}

}  // namespace wiesel

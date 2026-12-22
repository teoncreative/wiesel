//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include "networking/w_web_client.h"
#include "w_test.h"

using namespace wiesel;

namespace {

constexpr std::array<uint8_t, 4> kMask{1, 2, 3, 4};

std::string ServerFrame(uint8_t first, const std::string& payload) {
  std::string out(1, static_cast<char>(first));
  if (payload.size() < 126) {
    out.push_back(static_cast<char>(payload.size()));
  } else {
    out.push_back(126);
    out.push_back(static_cast<char>(payload.size() >> 8));
    out.push_back(static_cast<char>(payload.size()));
  }
  return out + payload;
}

struct Certificate {
  // Signed by itself, for 127.0.0.1.
  Certificate() {
    key = EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256");
    x509 = X509_new();
    X509_set_version(x509, X509_VERSION_3);
    ASN1_INTEGER_set(X509_get_serialNumber(x509), 1);
    X509_gmtime_adj(X509_getm_notBefore(x509), -60);
    X509_gmtime_adj(X509_getm_notAfter(x509), 3600);
    X509_set_pubkey(x509, key);
    X509_NAME* name = X509_NAME_new();
    X509_NAME_add_entry_by_txt(
        name, "CN", MBSTRING_ASC,
        reinterpret_cast<const unsigned char*>("wiesel test"), -1, -1, 0);
    X509_set_subject_name(x509, name);
    X509_set_issuer_name(x509, name);
    X509_NAME_free(name);
    X509_EXTENSION* san = X509V3_EXT_conf_nid(
        nullptr, nullptr, NID_subject_alt_name, "IP:127.0.0.1");
    X509_add_ext(x509, san, -1);
    X509_EXTENSION_free(san);
    X509_sign(x509, key, EVP_sha256());
  }

  ~Certificate() {
    X509_free(x509);
    EVP_PKEY_free(key);
  }

  EVP_PKEY* key;
  X509* x509;
};

// Answers every connection on loopback with `reply`, once a request came.
struct LocalServer {
  LocalServer(std::string reply, const Certificate* certificate)
      : reply(std::move(reply)) {
    accept = BIO_new_accept("127.0.0.1:0");
    if (certificate != nullptr) {
      context = SSL_CTX_new(TLS_server_method());
      SSL_CTX_use_certificate(context, certificate->x509);
      SSL_CTX_use_PrivateKey(context, certificate->key);
      BIO_set_accept_bios(accept, BIO_new_ssl(context, 0));
    }
    BIO_do_accept(accept);
    port = BIO_get_accept_port(accept);
    thread = std::thread([this] { Run(); });
  }

  ~LocalServer() {
    stopping = true;
    // wakes the accept
    BIO* knock = BIO_new_connect(("127.0.0.1:" + port).c_str());
    BIO_do_connect(knock);
    BIO_free_all(knock);
    thread.join();
    BIO_free_all(accept);
    SSL_CTX_free(context);
  }

  void Run() {
    while (BIO_do_accept(accept) > 0 && !stopping) {
      BIO* client = BIO_pop(accept);
      char buffer[4096];
      int count = BIO_read(client, buffer, sizeof(buffer));
      if (count > 0) {
        request.assign(buffer, static_cast<size_t>(count));
        BIO_write(client, reply.data(), static_cast<int>(reply.size()));
        BIO_flush(client);
      }
      BIO_free_all(client);
    }
  }

  std::string reply;
  std::string port;
  std::string request;
  BIO* accept = nullptr;
  SSL_CTX* context = nullptr;
  std::atomic<bool> stopping{false};
  std::thread thread;
};

constexpr std::chrono::milliseconds kPatience{3000};

}  // namespace

WIESEL_TEST(WebAddressesAreTakenApart) {
  auto address = WebAddress::Parse("https://mm.Example.com/v1/x?y=1#z");
  EXPECT_TRUE(address && address->secure && address->port == 443);
  EXPECT_TRUE(address->host == "mm.example.com");
  EXPECT_TRUE(address->path == "/v1/x?y=1");
  EXPECT_TRUE(address->HostHeader() == "mm.example.com");

  address = WebAddress::Parse("ws://127.0.0.1:8080");
  EXPECT_TRUE(address && !address->secure && address->port == 8080);
  EXPECT_TRUE(address->path == "/");
  EXPECT_TRUE(address->HostHeader() == "127.0.0.1:8080");

  address = WebAddress::Parse("wss://[::1]:9/a");
  EXPECT_TRUE(address && address->host == "::1" && address->port == 9);
  EXPECT_TRUE(address->HostHeader() == "[::1]:9");
}

WIESEL_TEST(BadWebAddressesAreRefused) {
  for (const char* text :
       {"", "example.com", "ftp://a", "http://", "http://a:0", "http://a:x",
        "http://a:99999", "http://[::1", "http://a b", "http://a/\r\nX: y",
        "http://user@a"}) {
    EXPECT_TRUE(!WebAddress::Parse(text));
  }
}

WIESEL_TEST(HttpResponsesAreReadInPieces) {
  std::string raw = "HTTP/1.1 200 OK\r\ncontent-LENGTH: 5\r\nX: y\r\n\r\nhello";
  HttpResponse response;
  for (size_t i = 0; i < raw.size(); i++) {
    EXPECT_TRUE(ParseHttpResponse(raw.substr(0, i), false, response) ==
                HttpParse::kIncomplete);
  }
  EXPECT_TRUE(ParseHttpResponse(raw, false, response) == HttpParse::kDone);
  EXPECT_TRUE(response.status == 200 && response.body == "hello");
  // cut off is not the same as finished
  EXPECT_TRUE(ParseHttpResponse(raw.substr(0, raw.size() - 1), true,
                                response) == HttpParse::kBroken);

  EXPECT_TRUE(ParseHttpResponse("HTTP/1.1 401 No\r\nTransfer-Encoding: "
                                "chunked\r\n\r\n3\r\nabc\r\nA\r\n0123456789"
                                "\r\n0\r\n\r\n",
                                false, response) == HttpParse::kDone);
  EXPECT_TRUE(response.status == 401 && response.body == "abc0123456789");
  EXPECT_TRUE(ParseHttpResponse("HTTP/1.0 200 OK\r\n\r\nall", true, response) ==
              HttpParse::kDone);
  EXPECT_TRUE(response.body == "all");
  EXPECT_TRUE(ParseHttpResponse("SSH-2.0\r\n\r\n", false, response) ==
              HttpParse::kBroken);
}

WIESEL_TEST(WebSocketFramesAreMasked) {
  std::string frame =
      EncodeWebSocketFrame(WebSocketOpcode::kText, "abcde", kMask);
  EXPECT_TRUE(frame == std::string("\x81\x85\x01\x02\x03\x04"
                                   "\x60\x60\x60\x60\x64"));
  // the two longer ways to write a length
  EXPECT_TRUE(
      EncodeWebSocketFrame(WebSocketOpcode::kText, std::string(300, 'x'), kMask)
          .size() == 300 + 8);
  EXPECT_TRUE(EncodeWebSocketFrame(WebSocketOpcode::kText,
                                   std::string(70000, 'x'), kMask)
                  .size() == 70000 + 14);
}

WIESEL_TEST(WebSocketMessagesSurviveAnyCut) {
  std::string long_text(1000, 'z');
  // whole, split in three with a ping in between, a pong nobody asked for
  std::string bytes = ServerFrame(0x81, long_text) + ServerFrame(0x01, "one ") +
                      ServerFrame(0x89, "hi") + ServerFrame(0x00, "two ") +
                      ServerFrame(0x8A, "") + ServerFrame(0x80, "three") +
                      ServerFrame(0x88, "\x03\xE8");
  for (size_t step : {size_t{1}, size_t{7}, bytes.size()}) {
    WebSocketReader reader;
    std::vector<std::string> seen;
    for (size_t at = 0; at < bytes.size(); at += step) {
      reader.Feed(std::string_view(bytes).substr(at, step));
      std::string payload;
      while (true) {
        auto event = reader.Next(payload);
        if (event == WebSocketReader::Event::kNone) {
          break;
        }
        seen.push_back(std::to_string(static_cast<int>(event)) + payload);
      }
    }
    EXPECT_TRUE(
        (seen == std::vector<std::string>{"1" + long_text, "2hi",
                                          "1one two three", "3\x03\xE8"}));
  }
}

WIESEL_TEST(BrokenWebSocketFramesAreNoticed) {
  for (const std::string& bytes :
       {ServerFrame(0xC1, "compressed"), std::string("\x81\x85masked"),
        ServerFrame(0x80, "continues nothing"), ServerFrame(0x09, "cut ping"),
        ServerFrame(0x83, "unknown"),
        std::string("\x81\x7F\x00\x00\x00\x00\x7F\xFF\xFF\xFF", 10)}) {
    WebSocketReader reader;
    reader.Feed(bytes);
    std::string payload;
    EXPECT_TRUE(reader.Next(payload) == WebSocketReader::Event::kBroken);
  }
}

WIESEL_TEST(PostReachesALocalServer) {
  LocalServer server("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}", nullptr);
  std::string error;
  auto response = HttpPostJson("http://127.0.0.1:" + server.port + "/v1/a",
                               R"({"b":1})", kPatience, error);
  EXPECT_TRUE(response && response->status == 200 && response->body == "{}");
  EXPECT_TRUE(server.request.starts_with("POST /v1/a HTTP/1.1\r\nHost: 127."));
  EXPECT_TRUE(server.request.ends_with("\r\n\r\n{\"b\":1}"));
}

// The one thing here that must never pass quietly.
WIESEL_TEST(UnknownCertificatesAreRefused) {
  Certificate certificate;
  LocalServer server("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}",
                     &certificate);
  std::string error;
  EXPECT_TRUE(!HttpPostJson("https://127.0.0.1:" + server.port, "{}", kPatience,
                            error));
  EXPECT_TRUE(error.starts_with("certificate refused"));
  error.clear();
  WebSocket socket;
  EXPECT_TRUE(
      !socket.Connect("wss://127.0.0.1:" + server.port, kPatience, error));
  EXPECT_TRUE(error.starts_with("certificate refused"));
  EXPECT_TRUE(!socket.is_open());
}

WIESEL_TEST(ServersThatDoNotAnswerAreGivenUp) {
  std::string error;
  auto start = std::chrono::steady_clock::now();
  // nobody listens on port 1
  EXPECT_TRUE(!HttpPostJson("http://127.0.0.1:1", "{}", kPatience, error));
  EXPECT_TRUE(!error.empty());
  // listens, but never accepts or says a word
  BIO* silent = BIO_new_accept("127.0.0.1:0");
  BIO_do_accept(silent);
  std::string port = BIO_get_accept_port(silent);
  EXPECT_TRUE(!HttpPostJson("http://127.0.0.1:" + port, "{}",
                            std::chrono::milliseconds(300), error));
  EXPECT_TRUE(error == "no answer in time");
  WebSocket socket;
  EXPECT_TRUE(!socket.Connect("ws://127.0.0.1:" + port,
                              std::chrono::milliseconds(300), error));
  BIO_free_all(silent);
  EXPECT_TRUE(std::chrono::steady_clock::now() - start < kPatience);
}

WIESEL_TEST(APlainWebServerIsNotAWebSocket) {
  LocalServer server("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", nullptr);
  WebSocket socket;
  std::string error;
  EXPECT_TRUE(
      !socket.Connect("ws://127.0.0.1:" + server.port, kPatience, error));
  EXPECT_TRUE(error == "refused: HTTP/1.1 200 OK");
}

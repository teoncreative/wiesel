
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_discord_rpc.h"

#include "util/w_utils.h"
#include "w_test.h"

#if defined(WIESEL_DISCORD_RPC) && defined(__linux__)
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <nlohmann/json.hpp>
#endif

using namespace wiesel;

WIESEL_TEST(TextIsCutBetweenLetters) {
  EXPECT_TRUE(TruncateUtf8("abc", 3) == "abc");
  EXPECT_TRUE(TruncateUtf8("abcd", 3) == "abc");
  // Two bytes each.
  const std::string turkish = "\xC5\x9F\xC4\x9F\xC4\xB1";
  EXPECT_TRUE(TruncateUtf8(turkish, 6) == turkish);
  EXPECT_TRUE(TruncateUtf8(turkish, 5) == turkish.substr(0, 4));
  EXPECT_TRUE(TruncateUtf8(turkish, 4) == turkish.substr(0, 4));
  EXPECT_TRUE(TruncateUtf8(turkish, 1).empty());
  EXPECT_TRUE(TruncateUtf8("", 0).empty());
}

#if defined(WIESEL_DISCORD_RPC) && defined(__linux__)

namespace {

// Stands in for Discord in a folder of its own, so that a test never reaches
// the one of whoever runs it.
class FakeDiscord {
 public:
  FakeDiscord() {
    folder_ = std::filesystem::temp_directory_path() / "wiesel_discord";
    std::filesystem::remove_all(folder_);
    std::filesystem::create_directories(folder_);
    setenv("XDG_RUNTIME_DIR", folder_.c_str(), 1);
  }

  ~FakeDiscord() {
    close(client_);
    close(server_);
    std::filesystem::remove_all(folder_);
  }

  // False where nobody may open a socket.
  bool Start() {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string path = (folder_ / "discord-ipc-0").string();
    path.copy(address.sun_path, sizeof(address.sun_path) - 1);
    server_ = socket(AF_UNIX, SOCK_STREAM, 0);
    return server_ >= 0 &&
           bind(server_, reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) == 0 &&
           listen(server_, 1) == 0;
  }

  nlohmann::json Accept() {
    client_ = accept(server_, nullptr, nullptr);
    timeval patience{.tv_sec = 5};
    setsockopt(client_, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof(patience));
    const nlohmann::json hello = Read();
    const std::string ready =
        R"({"cmd":"DISPATCH","evt":"READY","data":{"v":1,"user":)"
        R"({"id":"1","username":"somebody"}}})";
    const uint32_t head[2] = {1, static_cast<uint32_t>(ready.size())};
    write(client_, head, sizeof(head));
    write(client_, ready.data(), ready.size());
    return hello;
  }

  // Null when nothing comes.
  nlohmann::json Read() {
    uint32_t head[2] = {};
    if (recv(client_, head, sizeof(head), MSG_WAITALL) != sizeof(head)) {
      return nullptr;
    }
    std::string text(head[1], 0);
    recv(client_, text.data(), text.size(), MSG_WAITALL);
    return nlohmann::json::parse(text);
  }

 private:
  std::filesystem::path folder_;
  int server_ = -1;
  int client_ = -1;
};

}  // namespace

WIESEL_TEST(DiscordShowsTheLastStatus) {
  FakeDiscord discord;
  DiscordRPC rpc;
  rpc.Connect("not a number", DiscordRPC::Owner::kGame);
  EXPECT_TRUE(!rpc.BelongsToGame());
  rpc.Connect("", DiscordRPC::Owner::kGame);
  EXPECT_TRUE(!rpc.BelongsToGame());
  rpc.Connect("1234", DiscordRPC::Owner::kGame);
  EXPECT_TRUE(rpc.BelongsToGame());

  // Before Discord runs.
  auto now = DiscordRPC::Clock::now();
  rpc.Show({.details = "In the lobby"});
  rpc.Update(now);
  std::this_thread::sleep_for(std::chrono::milliseconds(700));
  if (!discord.Start()) {
    return;
  }
  const nlohmann::json hello = discord.Accept();
  EXPECT_TRUE(hello.value("client_id", "") == "1234");
  const nlohmann::json first = discord.Read();
  EXPECT_TRUE(first["cmd"] == "SET_ACTIVITY");
  EXPECT_TRUE(first["args"]["activity"]["details"] == "In the lobby");

  // Two at once, of which only the last one goes out, and that one later.
  std::string longer;
  for (int i = 0; i < 100; i++) {
    longer += "\xC5\x9F";
  }
  rpc.Show({.details = "Never seen"});
  rpc.Update(now + std::chrono::seconds(1));
  rpc.Show({.details = "Floor 3",
            .state = longer,
            .large_image = "https://example.com/a.png",
            .small_image = std::string(300, 'x'),
            .since = 1700000000,
            .players = 2,
            .most_players = 4});
  rpc.Update(now + std::chrono::seconds(2));
  rpc.Update(now + std::chrono::seconds(5));
  const nlohmann::json activity = discord.Read()["args"]["activity"];
  EXPECT_TRUE(activity["details"] == "Floor 3");
  EXPECT_TRUE(activity["state"] == longer.substr(0, 128));
  EXPECT_TRUE(activity["party"]["size"] == nlohmann::json({2, 4}));
  EXPECT_TRUE(activity["assets"]["large_image"] == "https://example.com/a.png");
  EXPECT_TRUE(!activity["assets"].contains("small_image"));
  EXPECT_TRUE(activity["timestamps"]["start"] == 1700000000);

  rpc.Clear();
  rpc.Update(now + std::chrono::seconds(10));
  EXPECT_TRUE(!discord.Read()["args"].contains("activity"));
}

#endif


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

#include <string>
#include <vector>

namespace wiesel {

// The log and the command line of the DeveloperConsole as a window of ImGui.
class ConsoleWindow {
 public:
  void Draw();

  // Puts the cursor into the command line.
  void Focus() { focus_input_ = true; }

 private:
  char input_[512] = {};
  std::vector<std::string> history_;
  int history_pos_ = -1;  // -1 is the new line
  bool focus_input_ = false;
};

}  // namespace wiesel

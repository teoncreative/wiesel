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

// A list of rows to pick one from, in the look of row::CategoryRow, whose
// rows can also be dragged to another place and removed.

namespace wiesel::editor::ui::list {

struct Row {
  std::string label;
  const char* icon = nullptr;
  std::string note;   // dimmed, on the right
  float fill = 0.0f;  // part of the row that is tinted, 0 to 1
  bool playing = false;
};

// What was done this frame, as indices of rows. -1 for nothing.
struct Action {
  int clicked = -1;
  int removed = -1;
  // Dragged from one place to another.
  int from = -1;
  int to = -1;
};

// Draws nothing for no rows. `can_remove` shows the buttons for it.
Action Sortable(const char* id, const std::vector<Row>& rows, int selected,
                bool can_remove = true);

}  // namespace wiesel::editor::ui::list

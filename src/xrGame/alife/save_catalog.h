// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a list of saves says of each: the game's time, the level, the actor's health. It is read from the first part of the
// world by a loader, once for a file as it is, and made into words on the game thread, whose alone all of this is.
#pragma once

#include "base/alife_space.h"
#include "xrAICore/Navigation/game_graph_space.h"

#include <optional>
#include <string>
#include <string_view>

namespace SaveCatalog
{
struct Line
{
    bool known{}; // false: the file is no save, or what its world begins with is damaged
    ALife::_TIME_ID time{}; // the beginning of the game for a save that is not known
    GameGraph::_LEVEL_ID level{GameGraph::_LEVEL_ID(-1)};
    std::string level_name;
    float health{1.f};
};

// The save as it is on the disk, without an extension. Waits until it is read; one that has been asked for and has come
// is there at once. While the files of a save get their names nothing is read: the next who asks has it read then.
[[nodiscard]] Line line(pcstr save_name);
// The same for who can wait: none while it is being read, asked for before the others.
[[nodiscard]] std::optional<Line> line_if_read(std::string_view save_name);
// Whether there is such a save and its file begins as one does; the level it is of is not looked for.
[[nodiscard]] bool is_there(pcstr save_name);
// Its line may be asked for in a moment.
void expect(std::string_view save_name);
// The save was written anew.
void changed(std::string_view save_name);
// Has the file system look at the folder again: files of it came or went past it.
void relist();
} // namespace SaveCatalog

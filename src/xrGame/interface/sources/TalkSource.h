// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the game itself brings into the player's talk. Nothing of it happens while nobody talks with him.
#pragma once

class CInventoryOwner;

namespace talk
{
// The partner says it.
void hear(const shared_str& text, pcstr speaker);
// A thing or money changed hands, a task was given: a line of the history with a picture. `look` names the node of the
// layout it is shown by, `part` the piece of the picture in its pixels.
void hand(pcstr caption, pcstr text, pcstr picture, pcstr look);
void hand(pcstr text, pcstr picture, const Frect& part, pcstr look);
// This one is spoken with and his voice is heard.
[[nodiscard]] bool is_heard(const CInventoryOwner& speaker);
} // namespace talk

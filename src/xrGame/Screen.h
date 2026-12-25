// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the world tells the interface and asks of it. The interface stands above and answers in Screen.cpp; before it is
// made and after it is gone nothing is shown and every answer is an empty one.
#pragma once

#include "condition/Vitals.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCommon/xr_vector.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

class CInventoryItem;

class CActor;
class CArtefact;
class CGrenade;
class CInventoryBox;
class CInventoryOwner;
class IInventoryHolder;
class CUIStatic;
struct GAME_NEWS_DATA;

namespace screen
{
struct Placement
{
    Fvector position;
    Fvector angles;
};

[[nodiscard]] bool exists();

// ---- notices
// A window of ui_custom_msgs.xml by its name. `seconds` when the file does not say how long it stays.
CUIStatic* notice(pcstr id, bool single, float seconds = -1.f);

// ---- the view
// The hands and what they hold.
void show_hands(bool shown);
// What the eye rests upon.
[[nodiscard]] collide::rq_result looked_at();
void show_crosshair(bool shown);
void spread_crosshair(float dispersion);
void close_crosshair();
#ifdef DEBUG
void spread_first_bullet(float dispersion);
#endif
// Where the harm came from is shown by the damage indicator, and not by the stock mark of a hit.
[[nodiscard]] bool shows_damage();
void mark_damage(const Fvector& from, float lost);
void mark_hit(const Fvector& from);
void mark_grenade(CGrenade& grenade);
void turn_grenade_marks(Fvector& around);

// ---- the player's state
enum class Gait : u8
{
    Normal,
    Crouch,
    Creep,
    Climb,
    Run,
    Sprint,
};
void show_gait(Gait gait);
void show_artefacts(const xr_vector<const CArtefact*>& belt);
void show_medicines(const vitals::Medicines& medicines);

// ---- dialogs
// Something takes the keys instead of the player.
[[nodiscard]] bool has_dialog();
void hide_dialogs();
void hide_top_dialog();

// ---- things
void item_taken(CInventoryItem* item, const IInventoryHolder& holder, bool viewed);
void item_lost(CInventoryItem* item);
void item_eaten(bool to_the_end);
[[nodiscard]] bool has_quick_slots();
void refresh_quick_slots(CActor& actor);
void end_trade();
// The player goes through a box or a body.
void search(CActor& actor, CInventoryBox& box);
void search(CActor& actor, CInventoryOwner& body);

// ---- the way to another level
struct Crossing
{
    GameGraph::_GRAPH_ID game_vertex;
    u32 level_vertex;
    Fvector position;
    Fvector angles;
    // Where he is put who refuses.
    std::optional<Placement> back;
    shared_str question;
    bool allowed;
};
void ask_crossing(const Crossing& crossing);

// ---- talk
void start_talk(bool unbreakable);
void stop_talk();
void refresh_questions();
void hear_answer(const shared_str& text, pcstr speaker);
// This one is spoken with and his voice is heard.
[[nodiscard]] bool is_heard(const CInventoryOwner& speaker);

// ---- the PDA
void refresh_pda();
void show_news(const GAME_NEWS_DATA& news);
void show_contacts(bool with_sound);

struct TaskMarks
{
    bool treasures{};
    bool quest_people{};
    bool secondary_tasks{};
    bool primary_objects{};
};
[[nodiscard]] TaskMarks task_marks();
void set_task_marks(const TaskMarks& marks);
} // namespace screen

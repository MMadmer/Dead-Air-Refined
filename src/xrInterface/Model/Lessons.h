// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lessons: short cards that show one button at the moment it is of use. ui_lessons.xml lists them, with the
// ui_lessons_*.xml of modules; a row of the same id replaces the one before. Each playthrough shows them anew, and its
// save keeps which it has shown (LessonsTold). A card stays until it could be read; one that could not was not shown.
#pragma once

#include "xrInterface/Model/ViewModel.h"

#include <optional>

extern int g_ui_lessons; // of the console: whether there are any

namespace ui
{
struct Lesson
{
    shared_str id;
    shared_str title, words;     // of the tables of strings
    shared_str pad_words;        // said to whoever holds a gamepad; none: the same
    shared_str sign;             // a pictogram beside the words
    shared_str picture;          // a picture of the layout above them
    xr_vector<int> actions;      // whose buttons it shows; none: the fact names one
    xr_vector<int> pad_actions;  // the same for a gamepad; none: it has no others
    shared_str when;             // the fact that calls for it; none: only a script shows it
    shared_str learnt;           // the fact that ends it; none: a button of it is pressed while the card is up
    int shows{1};                // in one playthrough
    float seconds{};             // it stays, no fewer than it takes to read it
};

// What the game says of a fact.
struct LessonFact
{
    bool so{};
    int action{-1}; // the button it is about, where the table names none
};

// Made of its row for what the player holds.
struct LessonCard
{
    shared_str id, title, words, sign, picture;
    xr_vector<int> actions;

    bool operator==(const LessonCard&) const = default;
};

struct Lessons final : Model
{
    Field<std::optional<LessonCard>> card{*this}; // the one on the screen

    // Of the game. A fact with a dot in its name is a function of a script.
    Query<LessonFact, const shared_str&> fact;
    Query<bool> calm;    // the player has eyes for a new card: no fight, no window
    Query<bool> in_view; // a card can be seen: nothing lies over the game
    Query<bool, int> pressed; // a button of the action is down

    void Load();
    // Once a frame, by the clock of the game.
    void Look(float now);

    // Shows it at the next calm moment, whatever its fact says. False: there is none of the name, or it is learnt.
    bool Show(const shared_str& id);
    void Learn(const shared_str& id);
    // What the playthrough has told and what it was about to tell.
    void Forget();
    [[nodiscard]] bool Learnt(const shared_str& id) const;

    // How often each was shown.
    struct Memory
    {
        shared_str id;
        int shown;
    };
    static constexpr int Done = -1; // it is learnt
    [[nodiscard]] const xr_vector<Memory>& Shown() const { return m_memory; }
    void Remember(const shared_str& id, int shown);

private:
    [[nodiscard]] const Lesson* Find(const shared_str& id) const;
    [[nodiscard]] int TimesShown(const shared_str& id) const;
    [[nodiscard]] bool Open(const Lesson& row) const;
    [[nodiscard]] bool Performed(const Lesson& row, const LessonCard& shown) const;
    [[nodiscard]] static LessonCard CardOf(const Lesson& row, int action);
    bool Put(const Lesson& row, int action, float now);
    void LookAtCard(float now);
    void Drop();

    struct Pause
    {
        shared_str id;
        float until;
    };

    xr_vector<Lesson> m_rows;
    xr_vector<Memory> m_memory;
    xr_vector<Pause> m_pauses;
    xr_vector<shared_str> m_asked; // by a script
    int m_action{-1};   // the button the fact of the card is about
    float m_since{};    // when the card came
    bool m_read{};      // it has been up for long enough
    bool m_performed{}; // since it came
    bool m_was_asked{}; // for it by a script
    float m_next{};  // when the facts are asked again
    float m_clear{}; // since when another card may come
    bool m_over{};   // nothing is left to teach
};
Lessons& lessons();

// The key of the action on what the player holds, 0: it has none there.
int lesson_key(int action);
} // namespace ui

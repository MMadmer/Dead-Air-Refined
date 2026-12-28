// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a window knows of the game (docs/dead-air/INTERFACE.md): models of fields, lists and commands. A model is filled by
// the game's side and shown by a view; neither includes the other. Every change has its number, so a view that looks at a
// model nothing changed in compares two numbers, and one that was hidden shows what changed since.
#pragma once

#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <functional>

namespace ui
{
class Model;

// The number of the last change of anything.
class Stamp
{
public:
    [[nodiscard]] static u32 Now() { return s_now; }

protected:
    static u32 Next() { return ++s_now; }

private:
    static inline u32 s_now{1};
};

// A part of a model that changes by itself.
class Part : public Stamp
{
public:
    explicit Part(Model& owner) : m_owner(owner) {}
    Part(const Part&) = delete;
    Part& operator=(const Part&) = delete;

    [[nodiscard]] u32 Changed() const { return m_changed; }

protected:
    void Touch();

private:
    Model& m_owner;
    u32 m_changed{1};
};

// The game's side sets a source: it writes what is true now, and is asked once a frame at the most, by views that are shown.
class Model
{
public:
    Model() = default;
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;
    virtual ~Model() = default;

    void SetSource(std::function<void()> source)
    {
        m_source = std::move(source);
        m_asked = u32(-1);
    }
    // Whether anything of the game fills it.
    [[nodiscard]] bool HasSource() const { return bool(m_source); }
    // Asks the source now, or not before the next frame.
    void Refresh();
    // Whatever is asked next is asked again in this frame: an act of the player changed the game.
    void Expire() { m_asked = u32(-1); }

    [[nodiscard]] u32 Changed() const { return m_changed; }

private:
    friend class Part;

    std::function<void()> m_source;
    u32 m_asked{u32(-1)};
    u32 m_changed{1};
};

inline void Part::Touch()
{
    m_changed = Next();
    m_owner.m_changed = m_changed;
}

// A value. What equals the one shown changes nothing: a source rounds to what is seen before it sets.
template <class T>
class Field final : public Part
{
public:
    explicit Field(Model& owner, T value = {}) : Part(owner), m_value(std::move(value)) {}

    bool Set(const T& value)
    {
        if (m_value == value)
            return false;
        m_value = value;
        Touch();
        return true;
    }
    const T& operator=(const T& value)
    {
        Set(value);
        return m_value;
    }

    [[nodiscard]] const T& Get() const { return m_value; }
    operator const T&() const { return m_value; }
    const T* operator->() const { return &m_value; }
    friend bool operator==(const Field& field, T value) requires std::is_enum_v<T> { return field.m_value == value; }

private:
    T m_value;
};

// Rows of a list. T has `key()`, the same for the same thing from frame to frame, and ==.
template <class T>
class List final : public Part
{
public:
    struct Row
    {
        T value;
        u32 changed;
    };

    explicit List(Model& owner) : Part(owner) {}

    // The list as it is now. Rows that stayed what they were keep their number.
    void Set(xr_vector<T>&& rows)
    {
        bool order = rows.size() != m_rows.size();
        bool any = order;
        xr_vector<Row> now;
        now.reserve(rows.size());
        for (size_t i = 0; i < rows.size(); ++i)
        {
            // Nearly always it stands where it stood.
            const Row* was = i < m_rows.size() && m_rows[i].value.key() == rows[i].key() ? &m_rows[i] : nullptr;
            if (!was)
            {
                order = any = true;
                const auto it = std::ranges::find_if(m_rows, [&](const Row& row) { return row.value.key() == rows[i].key(); });
                was = it != m_rows.end() ? &*it : nullptr;
            }
            const bool same = was && was->value == rows[i];
            any |= !same;
            now.push_back({std::move(rows[i]), same ? was->changed : Stamp::Now() + 1});
        }
        if (!any)
            return;
        m_rows = std::move(now);
        Touch();
        if (order)
            m_ordered = Changed();
    }
    void Clear() { Set({}); }

    [[nodiscard]] const xr_vector<Row>& Rows() const { return m_rows; }
    [[nodiscard]] size_t Size() const { return m_rows.size(); }
    [[nodiscard]] bool Empty() const { return m_rows.empty(); }
    [[nodiscard]] const T& operator[](size_t i) const { return m_rows[i].value; }
    template <class Key>
    [[nodiscard]] const T* Find(const Key& key) const
    {
        const auto it = std::ranges::find_if(m_rows, [&](const Row& row) { return row.value.key() == key; });
        return it != m_rows.end() ? &it->value : nullptr;
    }
    // When a row came, went or moved.
    [[nodiscard]] u32 Ordered() const { return m_ordered; }

private:
    xr_vector<Row> m_rows;
    u32 m_ordered{1};
};

// What the player may ask of the game. The game's side sets what it does; it answers nothing when it is done, else the id of
// the string that says why not.
template <class... Args>
class Command
{
public:
    using Act = std::function<pcstr(Args...)>;

    void Set(Act act) { m_act = std::move(act); }
    explicit operator bool() const { return bool(m_act); }

    pcstr operator()(Args... args) const { return m_act ? m_act(std::forward<Args>(args)...) : nullptr; }

private:
    Act m_act;
};

// What a view asks about one thing by its number or its name, too many to be a list. Where nothing answers, as in a test
// without a game, the default comes.
template <class Result, class... Args>
class Query
{
public:
    using Answer = std::function<Result(Args...)>;

    void Set(Answer answer) { m_answer = std::move(answer); }
    explicit operator bool() const { return bool(m_answer); }

    Result operator()(Args... args) const { return m_answer ? m_answer(std::forward<Args>(args)...) : Result{}; }

private:
    Answer m_answer;
};

// Of a view: which part of a model goes to which setter.
class Binder
{
public:
    // `show` is called with the value now, and again after each change of it.
    template <class T, class Show>
    void Bind(const Field<T>& field, Show&& show)
    {
        m_rows.push_back({&field, [&field, show = std::forward<Show>(show)] { show(field.Get()); }});
    }
    template <class T, class View, class Value>
    void Bind(const Field<T>& field, View* view, void (View::*show)(Value))
    {
        m_rows.push_back({&field, [&field, view, show] { (view->*show)(field.Get()); }});
    }
    // A list, or a part whose whole is looked at.
    void Watch(const Part& part, std::function<void()> show) { m_rows.push_back({&part, std::move(show)}); }

    // From the view's Update, which runs while it is shown. Asks the model and shows what changed since the last time.
    // True: something did.
    bool Show(Model& model);
    // Everything is shown anew the next time: the view was built again.
    void Forget() { m_seen = 0; }
    void Clear()
    {
        m_rows.clear();
        m_seen = 0;
    }

private:
    struct Row
    {
        const Part* part;
        std::function<void()> show;
    };
    xr_vector<Row> m_rows;
    u32 m_seen{};
};
} // namespace ui

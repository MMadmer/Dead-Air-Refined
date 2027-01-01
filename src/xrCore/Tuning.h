// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of the engine's own subjects. The numbers, names and lists that decide how a thing behaves, looks and sounds
// stand in configs\engine\<subject>.ltx; the code holds the mechanism alone (docs/dead-air/DATA.md).
//
//     struct Recoil
//     {
//         float back, rise;
//         void Read(const Tuning::Section& in)
//         {
//             in(back, "back");
//             in(rise, "rise", 0.f, 2.f);
//         }
//     };
//     const Tuning::Table<Recoil> g_recoil{"engine_recoil"};
//     ... g_recoil->back
//
// The files lie over system.ltx before the modules do, so a module changes a key as it changes any other of the game. All
// tables are read together then, before anything of the game is made; a read costs what a member costs, and between two
// readings nothing changes them, so any thread reads them. The code has no second value of its own: a key that is not there
// is named and stops the start.
#pragma once

#include "xrCore/xr_ini.h"

#include <array>
#include <functional>
#include <limits>
#include <type_traits>

namespace Tuning
{
struct Report;

// One section while it is read.
class Section
{
    const CInifile& m_settings;
    Report& m_report;
    shared_str m_name;

    bool Has(pcstr key) const;     // names the key when it is not there
    void Mistaken(pcstr key) const; // names a value that may not be
    static void Parts(pcstr line, xr_vector<xr_string>& parts);

    template <typename T>
    static T Of(const xr_string& part)
    {
        if constexpr (std::is_same_v<T, xr_string>)
            return part;
        else if constexpr (std::is_same_v<T, shared_str>)
            return shared_str(part.c_str());
        else if constexpr (std::is_floating_point_v<T>)
            return T(atof(part.c_str()));
        else
            return T(atoll(part.c_str()));
    }

public:
    Section(const CInifile& settings, Report& report, pcstr name) : m_settings(settings), m_report(report), m_name(name) {}

    const shared_str& name() const { return m_name; }
    bool exists() const { return m_settings.section_exist(m_name); }

    template <typename T>
    void operator()(T& value, pcstr key) const
    {
        if (!Has(key))
            return;
        if constexpr (std::is_same_v<T, shared_str> || std::is_same_v<T, xr_string>)
            value = m_settings.r_string(m_name.c_str(), key);
        else
            value = m_settings.read<T>(m_name.c_str(), key);
    }

    template <typename T>
    void operator()(T& value, pcstr key, std::type_identity_t<T> least,
        std::type_identity_t<T> most = std::numeric_limits<T>::max()) const
    {
        (*this)(value, key);
        if (value >= least && value <= most)
            return;
        Mistaken(key);
        value = value < least ? least : most;
    }

    // "least, most" of a roll or of a way from one to the other, both within the bounds.
    template <typename T>
    void operator()(_vector2<T>& pair, pcstr key, std::type_identity_t<T> least, std::type_identity_t<T> most) const
    {
        (*this)(pair, key);
        if (pair.x >= least && pair.x <= pair.y && pair.y <= most)
            return;
        Mistaken(key);
        pair.set(least, least);
    }

    // "a, b, c": as many as there are, or exactly as many as the array holds.
    template <typename T>
    void operator()(xr_vector<T>& values, pcstr key) const
    {
        values.clear();
        if (!Has(key))
            return;
        xr_vector<xr_string> parts;
        Parts(m_settings.r_string(m_name.c_str(), key), parts);
        for (const xr_string& part : parts)
            values.push_back(Of<T>(part));
    }

    template <typename T, size_t N>
    void operator()(std::array<T, N>& values, pcstr key) const
    {
        xr_vector<T> read;
        (*this)(read, key);
        if (read.size() != N)
            return Mistaken(key);
        for (size_t i = 0; i < N; ++i)
            values[i] = std::move(read[i]);
    }

    template <typename T, size_t N>
    void operator()(std::array<T, N>& values, pcstr key, std::type_identity_t<T> least, std::type_identity_t<T> most) const
    {
        (*this)(values, key);
        for (T& value : values)
            if (!(value >= least && value <= most))
                Mistaken(key), value = least;
    }

    // A key that may be absent, where its absence has a meaning of its own. Answers whether it is there.
    template <typename T>
    bool maybe(T& value, pcstr key) const
    {
        if (!m_settings.line_exist(m_name.c_str(), key))
            return false;
        (*this)(value, key);
        return true;
    }

    // Each line `name = value` of a section that is a list, in the order of the names.
    void each(const std::function<void(pcstr name, pcstr value)>& line) const;
    // The same with every value read as a T.
    template <typename T>
    void each(const std::function<void(pcstr name, const T& value)>& line) const
    {
        each([&](const pcstr key, pcstr) {
            T value{};
            (*this)(value, key);
            line(key, value);
        });
    }

    // Another section; every section whose name begins so.
    Section beside(pcstr name) const { return Section(m_settings, m_report, name); }
    void each_beside(pcstr beginning, const std::function<void(const Section&)>& section) const;
};

class TableBase
{
    friend struct Tables;
    TableBase* m_next{};
    pcstr m_section;

protected:
    explicit TableBase(pcstr section);
    ~TableBase() = default;

public:
    TableBase(const TableBase&) = delete;
    TableBase& operator=(const TableBase&) = delete;
    virtual void Read(const Section& in) = 0;
    virtual void Forget() = 0;
};

// A table lives as long as the program: a global of the file that uses it.
template <typename T>
class Table final : TableBase
{
    T m_value{};

    void Read(const Section& in) override
    {
        T value{};
        value.Read(in);
        m_value = std::move(value);
    }
    void Forget() override { m_value = T{}; }

public:
    explicit Table(pcstr section) : TableBase(section) {}
    const T& operator*() const { return m_value; }
    const T* operator->() const { return &m_value; }
};

// What stands in configs\engine, a file a subject, over the settings.
void Compose(CInifile& settings);
// Every table out of the settings. Answers what is missing or may not be, a line for each, or nothing.
xr_string ReadAll(const CInifile& settings);
// One section, read by `read`. Answers as ReadAll does.
xr_string Read(const CInifile& settings, pcstr section, const std::function<void(const Section&)>& read);
// The sections the tables read; what stands in them and is asked for by no table.
xr_set<xr_string> Sections(const CInifile& settings);
xr_string Unread(const CInifile& settings);
void ForgetAll();
} // namespace Tuning

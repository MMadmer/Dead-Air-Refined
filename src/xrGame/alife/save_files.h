// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The files of a save on the disk and the way a new set of them takes the place of the last one
// (docs/dead-air/SAVE_COMPATIBILITY.md, "Capture and commit").
//
// The new set is written beside the last one, as drafts that bear the number of the save. A marker says that they are being
// put in place and what the last set held. From there on every step gives one file its name: the last world becomes its
// backup first, so there is no save of this name until the new world has it, by the last step. Whatever ends the program
// between two steps, what lies on the disk says where it stopped, and `settle` goes on from there.
#pragma once

#include "xrCore/Platform/File.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <system_error>

namespace SaveFiles
{
enum Part : u32
{
    World, // .scop, .sav in the oldest saves
    Scripts, // .scoc
    Extension, // .scov
};
inline constexpr std::array kParts{World, Scripts, Extension};

class Names
{
public:
    // The path of the world's file.
    explicit Names(std::string_view world);

    [[nodiscard]] const std::string& operator[](const Part part) const { return m_names[part]; }
    [[nodiscard]] std::string backup(Part part) const;
    [[nodiscard]] std::string draft(Part part, u64 id) const;
    [[nodiscard]] std::string marker() const;
    [[nodiscard]] std::string picture() const; // as the console command that saves names it

private:
    std::array<std::string, 3> m_names;
};

// While one lives no file of a save changes its name here: whoever reads several of them reads one set.
class Still
{
public:
    Still();
    // Only when none is changing it now.
    explicit Still(std::try_to_lock_t);
    explicit operator bool() const { return m_names.owns_lock(); }

private:
    std::shared_lock<std::shared_mutex> m_names;
};
// Another number after every change of such names: what was read before it may be another set.
[[nodiscard]] u64 changes();

enum class Read
{
    Done,
    Missing,
    Refused, // it is there and cannot be read
};
[[nodiscard]] Read read(const std::string& path, xr_vector<u8>& out);

// The disk begins to write at once, and nobody waits for it before `commit`.
[[nodiscard]] std::error_code write_draft(const std::string& path, std::span<const Platform::Bytes> parts);
// Drafts nobody will put in place.
void discard(const Names& names, u64 id);

// The player deletes a save: with it goes everything that bears its name. Of several refusals the first is told.
std::error_code remove(const Names& names);

// How many steps a test lets a commit or its end make before the program is cut off.
inline constexpr u32 kAllSteps = u32(-1);

struct NewSet
{
    u64 id{};
    bool scripts{}; // whether it has a part of the scripts; the last one's goes when not
};
// Puts the drafts in the place of the last set. After an error the last set stands and the drafts are gone, or, when the
// disk refuses that as well, both wait for `settle` with their marker.
[[nodiscard]] std::error_code commit(const Names& names, const NewSet& set, u32 steps = kAllSteps);

enum class Settled
{
    Nothing, // no marker was there
    New, // the new set stands
    Last, // the last one does, or there is no save of this name as there was none
    Stuck, // neither can be put in place now; the marker and every file stay
};
// Ends what a program that was cut off, or a disk that refused, left half done.
Settled settle(const Names& names, u32 steps = kAllSteps);
struct Swept
{
    bool settled{}; // something was
    bool stuck{};
};
// The same for every save of a folder, whose path ends with a delimiter. Drafts of saves that were cut off before their
// marker go too, an hour after they were written.
Swept settle_folder(const std::string& folder);

// A storage script that writes its file itself writes it over the last save's. `lend_scripts` keeps that one, `take_scripts`
// makes a draft of what was written, tells whether anything was, and gives the last save its own back.
[[nodiscard]] std::error_code lend_scripts(const Names& names, u64 id);
[[nodiscard]] std::error_code take_scripts(const Names& names, u64 id, bool& written);
} // namespace SaveFiles

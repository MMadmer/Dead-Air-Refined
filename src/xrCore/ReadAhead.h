// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Reads that nobody waits for (docs/dead-air/ASSETS.md, "Reading ahead"). Who knows what files will be read in a moment names
// them here, and a job has the system bring their bytes from the disk, many files at once: the thread that opens them
// finds them in the memory. Nothing rests on it: what has not been brought is read as it is opened.
#pragma once

#include "Platform/File.h"
#include "xrCommon/xr_vector.h"

#include <functional>
#include <utility>

namespace ReadAhead
{
// What the wishes that are met together ask for.
class Batch
{
public:
    // Given a file, names what else will be read: a part of it, other files. Of the bytes it may read those that were asked for
    // before it.
    using More = std::function<void(Batch&, Platform::Bytes file)>;
    static constexpr size_t WHOLE = size_t(-1);

    // The first bytes of a file by the name r_open takes, and then what `more` names. A file that lies packed in an archive
    // comes whole, and `more` is not asked: its bytes cannot be read as they lie.
    void file(pcstr name, size_t first = WHOLE, More more = {});
    // Bytes of the file `more` was given.
    void part(Platform::Bytes bytes) { m_parts.push_back(bytes); }

    // Brings everything that was named, and what is named meanwhile. It waits for the disk.
    void bring();

private:
    xr_vector<Platform::Bytes> m_parts;
    xr_vector<std::pair<Platform::Bytes, More>> m_more;
    xr_vector<Platform::FileMapping> m_opened;
};

// Asked by the job: to look up what a thing's files are costs the one who wishes nothing.
using Wish = std::function<void(Batch&)>;

// From any thread. The older wish is met first.
void add(Wish wish);

// While one lives no name is looked up and no file read here, and what was wished for before is forgotten: for a change of
// what the names mean, and for the end.
class Pause
{
public:
    Pause();
    ~Pause();
    Pause(const Pause&) = delete;
    Pause& operator=(const Pause&) = delete;
};
} // namespace ReadAhead

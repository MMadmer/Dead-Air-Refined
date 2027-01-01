// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What lies over the game's own files. The kernel reads files, configs, layouts and motions without knowing who changes them:
// the modules of mods answer here (src/xrXms/Layers.cpp). Where nobody answers the game is what its files say.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xr_types.h"

#include <span>

class CInifile;
class XMLDocument;
class shared_str;

// What is said of one motion of a model over its own file.
struct MotionChange
{
    xr_string name;
    bool has_speed{false};
    float speed{1.f};
    u16 set{0}, clear{0}; // motion flags (esm*) to raise and to drop
};

// A layer is a number: 0 is the game, a greater one lies over a lesser.
class FileLayers
{
public:
    virtual ~FileLayers() = default;

    // ---- files
    // Once, when everything of the game itself is in the list of files.
    virtual void Mount() {}
    // Where a file known by this path really lies; null: there.
    virtual pcstr PlaceOf(pcstr /*known*/) const { return nullptr; }
    virtual u16 LayerOf(pcstr /*path*/) const { return 0; }
    // The list of files was made again under this path.
    virtual void Rescanned(pcstr /*path*/) {}

    // ---- configs
    // Whether what a section inherits and what it says itself will be asked.
    virtual bool Tracks() const { return false; }
    // Whether a section may be said again by another layer.
    virtual bool Merges() const { return false; }
    // The file that is being read, on this thread; they lie in one another.
    virtual void Enter(pcstr /*file*/) {}
    virtual void Leave() {}
    virtual u16 LayerNow() const { return 0; }
    virtual void SectionMade(const CInifile& /*ini*/, const shared_str& /*section*/, u16 /*layer*/) {}
    // The file that is being read says again what an item of its layer has made.
    virtual void ItemSaidAgain(const shared_str& /*section*/, u16 /*layer*/) const {}
    virtual void KeyDisputed(pcstr /*key*/, pcstr /*loser*/, pcstr /*winner*/) {}
    // The name patches know the file by; empty: no patch can be for it.
    virtual xr_string PatchedName(pcstr /*file*/) const { return {}; }
    // True: something of it was for this ini. `files` are sorted and unique.
    virtual bool Patch(CInifile& /*ini*/, const xr_vector<xr_string>& /*files*/) const { return false; }

    // ---- layouts and models
    virtual void Patch(XMLDocument& /*document*/, pcstr /*file*/) const {}
    virtual std::span<const MotionChange> MotionsOf(pcstr /*model*/) const { return {}; }
};

FileLayers& file_layers();
// Before the file system starts. `layers` lives as long as the program.
void set_file_layers(FileLayers& layers);

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The keys of the motions of one file, in one block of memory. A clip is laid out by its frames: the turns of all the
// tracks that turn, four tracks side by side, then their places the same way, so a pose is read from two neighbouring runs
// of bytes. A track that stands still through a clip is one key beside the frames. The keys are the file's own, bit for bit.
#pragma once

#include "xrCore/Animation/BoneSet.h"
#include "xrCore/_quaternion.h"
#include "xrCore/_vector3d.h"

#include <span>

#pragma pack(push, 2)
struct CKeyQR
{
    s16 x, y, z, w; // rotation
    bool operator==(const CKeyQR&) const = default;
};
struct CKeyQT8
{
    s8 x1, y1, z1;
};
struct CKeyQT16
{
    s16 x1, y1, z1;
};
#pragma pack(pop)

// How a bone is turned and where it stands about its parent.
struct alignas(16) BoneKey
{
    Fquaternion Q;
    Fvector T;
    float unused;
};

class ClipSet
{
public:
    // In place of a bone, for a track that moves none.
    static constexpr u16 nobody = BoneSet::capacity;
    // What the keys of a pose are read into: one for every bone, and one for nobody.
    static constexpr u32 key_count = BoneSet::capacity + 1;

    // A track of a clip as a file has it. A place is key * scale + base, or the base alone when there are no keys.
    struct Track
    {
        u16 number{};
        const CKeyQR* turns{};
        bool one_turn{}; // for all the frames
        const CKeyQT16* places{};
        const CKeyQT8* small_places{};
        Fvector scale{}, base{};
    };

    // A clip's moment: what lies between two of its frames.
    struct Moment
    {
        u32 frame{}, next{};
        float share{}; // of the next one
    };

    void reserve(size_t bytes) { m_block.reserve(bytes); }
    // The clips are numbered as they come. A track that is not among these is not told by the clip.
    void add(u32 frames, std::span<const Track> tracks, u32 track_count);
    void finish();

    u32 size() const { return u32(m_clips.size()); }
    u32 frames(u32 clip) const { return m_clips[clip].frames; }
    // Whether it has every track of the file.
    bool whole(u32 clip) const { return m_clips[clip].whole; }
    Moment at(u32 clip, float seconds) const;

    // The keys of the wanted bones. `bones`: of every track of the file its bone, or nobody. `wanted` and `keys` have
    // key_count entries, and nobody is never wanted. What the clip does not tell stays as it was in the keys; those of
    // other bones may be written too.
    void sample(u32 clip, const Moment& moment, const u16* bones, const u8* wanted, BoneKey* keys) const;

    size_t bytes() const { return m_block.capacity() + m_clips.capacity() * sizeof(Clip); }

private:
    struct Clip
    {
        u32 frames{1};
        u32 start{}; // in the block
        u16 turns{}, places{}; // fours of tracks
        u16 still_turns{}, still_places{}; // tracks
        bool whole{};
    };
    struct Layout;

    xr_vector<Clip> m_clips;
    xr_vector<u8> m_block;
};

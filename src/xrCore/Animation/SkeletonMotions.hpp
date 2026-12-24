//---------------------------------------------------------------------------
#ifndef SkeletonMotionsH
#define SkeletonMotionsH

#include "Bone.hpp"
#include "ClipSet.h"
#include "SkeletonMotionDefs.hpp"

#include <atomic>
#include <utility>

// fwd. decl.
class CKinematicsAnimated;
class CBlend;
class IKinematics;

// callback
using PlayCallback = void (*)(CBlend* P);

//*** Key frame definition ************************************************************************
enum
{
    flTKeyPresent = (1 << 0),
    flRKeyAbsent = (1 << 1),
    flTKey16IsBit = (1 << 2),
};
class motion_marks
{
public:
    using interval = std::pair<float, float>;
private:
    using STORAGE = xr_vector<interval>;
    using ITERATOR = STORAGE::iterator;
    using C_ITERATOR = STORAGE::const_iterator;

    STORAGE intervals;

public:
    shared_str name;
    void Load(IReader*);
    void Save(IWriter*);
    [[nodiscard]] bool is_empty() const { return intervals.empty(); }
    [[nodiscard]] const STORAGE& all() const { return intervals; }
    [[nodiscard]] const interval* pick_mark(float const& t) const;
    [[nodiscard]] bool is_mark_between(float const& t0, float const& t1) const;
    [[nodiscard]] float time_to_next_mark(float time) const;
};

const float fQuantizerRangeExt = 1.5f;
class CMotionDef
{
public:
    u16 bone_or_part;
    u16 motion;
    u16 speed; // quantized: 0..10
    u16 power; // quantized: 0..10
    u16 accrue; // quantized: 0..10
    u16 falloff; // quantized: 0..10
    u16 flags;
    xr_vector<motion_marks> marks;

    IC float Dequantize(u16 V) const { return float(V) / 655.35f; }
    IC u16 Quantize(float V) const
    {
        s32 t = iFloor(V * 655.35f);
        clamp(t, 0, 65535);
        return u16(t);
    }

    void Load(IReader* MP, u32 fl, u16 vers);
    [[nodiscard]] u32 mem_usage() const { return sizeof(*this); }
    ICF float Accrue() const { return fQuantizerRangeExt * Dequantize(accrue); }
    ICF float Falloff() const { return fQuantizerRangeExt * Dequantize(falloff); }
    ICF float Speed() const { return Dequantize(speed); }
    ICF float Power() const { return Dequantize(power); }
    bool StopAtEnd();
};
struct accel_str_pred
{
    IC bool operator()(const shared_str& x, const shared_str& y) const { return xr_strcmp(x, y) < 0; }
};
using accel_map = xr_map<shared_str, u16, accel_str_pred>;
using MotionDefVec = xr_vector<CMotionDef>;

// A part as a file of motions has it: its bones by name.
struct motion_part
{
    shared_str name;
    xr_vector<shared_str> bones;
};

// partition
class CPartDef
{
public:
    shared_str Name;
    xr_vector<u32> bones;
    CPartDef() : Name(nullptr){};

    [[nodiscard]]
    u32 mem_usage() const { return u32(sizeof(*this) + bones.size() * sizeof(u32) + sizeof(Name)); }
};
class CPartition
{
    CPartDef P[MAX_PARTS];

public:
    IC CPartDef& operator[](u16 id) { return P[id]; }
    IC const CPartDef& part(u16 id) const { return P[id]; }
    [[nodiscard]] u16 part_id(const shared_str& name) const;
    [[nodiscard]] u32 mem_usage() const { return P[0].mem_usage() * MAX_PARTS; }
    // The parts of the model's motions, or what the model's own <model>.ltx has in their place.
    void load(IKinematics* V, pcstr model_name, const xr_vector<motion_part>& parts);

    [[nodiscard]] u8 count() const
    {
        u8 ret = 0;
        for (u8 i = 0; i < MAX_PARTS; ++i)
            if (P[i].Name.size())
                ret++;
        return ret;
    };
};

// The motions of one file, shared by the models that name it. What it holds is the file's alone: the skeleton it is loaded
// with only says which bone hangs on which, to close a loop.
struct motions_value
{
    accel_map m_motion_map; // motion associations
    accel_map m_cycle; // motion data itself (shared)
    accel_map m_fx; // motion data itself (shared)
    xr_vector<motion_part> m_parts;
    xr_vector<shared_str> m_tracks; // the bone of every track
    ClipSet m_clips; // a clip a motion
    MotionDefVec m_mdefs;

    shared_str m_id;
    size_t m_bytes{};
    std::atomic<u32> m_users{};

    // What is wrong in the file is told to the log and left out. False: it has no motions, or none the game can read.
    bool load(pcstr N, IReader& data, const vecBones& bones);
    [[nodiscard]] size_t mem_usage() const;
};

// One user of a set of motions.
class shared_motions
{
    motions_value* p_{};

public:
    shared_motions() = default;
    // Takes over a use that is counted already.
    explicit shared_motions(motions_value* taken) : p_(taken) {}
    shared_motions(const shared_motions& rhs) : p_(rhs.p_)
    {
        if (p_)
            p_->m_users.fetch_add(1, std::memory_order_relaxed);
    }
    shared_motions(shared_motions&& rhs) noexcept : p_(std::exchange(rhs.p_, nullptr)) {}
    shared_motions& operator=(shared_motions rhs) noexcept
    {
        std::swap(p_, rhs.p_);
        return *this;
    }
    ~shared_motions()
    {
        if (p_)
            p_->m_users.fetch_sub(1, std::memory_order_acq_rel);
    }

    explicit operator bool() const { return p_ != nullptr; }
    bool operator==(const shared_motions& rhs) const { return p_ == rhs.p_; }

    [[nodiscard]] accel_map* motion_map() const
    {
        VERIFY(p_);
        return &p_->m_motion_map;
    }

    [[nodiscard]] accel_map* cycle() const
    {
        VERIFY(p_);
        return &p_->m_cycle;
    }

    [[nodiscard]] accel_map* fx() const
    {
        VERIFY(p_);
        return &p_->m_fx;
    }

    [[nodiscard]] const xr_vector<motion_part>& parts() const
    {
        VERIFY(p_);
        return p_->m_parts;
    }

    [[nodiscard]] const xr_vector<shared_str>& tracks() const
    {
        VERIFY(p_);
        return p_->m_tracks;
    }

    [[nodiscard]] const ClipSet& clips() const
    {
        VERIFY(p_);
        return p_->m_clips;
    }

    [[nodiscard]] MotionDefVec* motion_defs() const
    {
        VERIFY(p_);
        return &p_->m_mdefs;
    }

    [[nodiscard]] CMotionDef* motion_def(u16 idx) const
    {
        VERIFY(p_);
        return &p_->m_mdefs[idx];
    }

    [[nodiscard]] const shared_str& id() const
    {
        VERIFY(p_);
        return p_->m_id;
    }
};
//---------------------------------------------------------------------------
#endif

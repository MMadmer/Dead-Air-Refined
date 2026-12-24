// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Threading/Lock.hpp"

#include <atomic>

// When the poses of skeletons change and when they are only read. While the world is simulated, a skeleton is posed
// whenever its owner asks. publish() ends that: the skeletons the last reading asked for are posed by jobs, and until
// release() a skeleton is posed once at most and stands still after it. So the passes of the picture, sight, bullets and
// sound, which run beside one another, all read one pose, and read it without a lock.
namespace poses
{
class Posed
{
public:
    // The game's thread, before the reading: its motions advance to this frame and tell the ends they come to.
    virtual void pose_advance() = 0;
    // Any thread, in the reading: the pose of this frame, unless it is made already.
    virtual void pose_make() = 0;
    // The game's thread, once the jobs have made what was asked for: the bounds of the pose become those of the model.
    // The jobs themselves read the bounds of other models, by the rays under the feet.
    virtual void pose_bound() = 0;
    // The game's thread, after the reading: what a pose made in it could not change or tell under its readers.
    virtual void pose_settle() = 0;

protected:
    Posed() = default;
    ~Posed() = default;

private:
    friend class Phase;
    std::atomic<bool> m_asked{};
    std::atomic<bool> m_unsettled{};
};

class Phase
{
public:
    // Zero while the world is simulated, else the number of this reading: never the same twice.
    u32 reading() const
    {
        const u32 turn = m_turn.load(std::memory_order_acquire);
        return turn & 1 ? turn : 0;
    }

    // The skeleton is drawn: the next reading begins with its pose made.
    void ask(Posed& skeleton);
    // The skeleton has something to settle once this reading ends.
    void settle_later(Posed& skeleton);
    // The skeleton goes: nothing of it is made or settled.
    void forget(Posed& skeleton);

    // The game's thread, while nothing else touches a skeleton.
    void publish();
    void release();

private:
    using List = xr_vector<Posed*>;

    std::atomic<u32> m_turn{};
    Lock m_lock;
    List m_asked;
    List m_unsettled;
    // What publish() and release() go through: the end of a motion may take a skeleton of the list away.
    List m_making;
    List m_settling;
};

Phase& phase();
} // namespace poses

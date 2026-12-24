// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Questions of the way. A creature asks on the game thread, a worker does the work beside the picture, and the game
// thread takes the answer when the work of the frame has ended: what a creature goes by never changes under whoever
// reads it. A question is a ticket and nothing waits for one. Who asks anew, gives up or goes away leaves a ticket that
// nobody answers.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

namespace Nav
{
class Agent;

struct Ticket
{
    u32 slot{u32(-1)};
    u32 generation{};

    explicit operator bool() const { return slot != u32(-1); }
    bool operator==(const Ticket&) const = default;
};

enum class State : u8
{
    None, // the question of the ticket is no more
    Queued,
    Running, // a slice of the work is done, the next one comes with the next frame
    Found,
    Failed,
};

// What the work came to.
enum class Outcome : u8
{
    Open, // not begun
    More, // a slice of it is done
    Found,
    NoWay, // none leads there
    Unfit, // one does, and the body cannot take it from where it stands
};

// A search that finds nothing is the dearest of all and finds nothing again: who fails so many times in a row is not
// heard for a while.
struct Patience
{
    u32 failures{1};
    u32 rest{}; // ms
    bool of_the_question{}; // another question is another matter: it is heard at once
};

class Service
{
public:
    // Who works for the service. start(): a worker calls work() before the frame ends, two of one key never at the same
    // time. stop(): takes back what has not begun.
    struct Workers
    {
        void (*start)(Agent& agent, const void* key);
        void (*stop)(Agent& agent);
    };

    explicit Service(const Workers& workers) : m_workers(workers) {}
    Service(const Service&) = delete;

    State state(Ticket ticket) const;
    // Hands out what the frame's work came to, in the order it was asked for. The game thread's, when no worker works.
    void deliver(u32 now);

private:
    friend class Agent;

    struct Slot
    {
        Agent* agent{};
        const void* key{};
        u32 generation{};
        State state{State::None};
        u32 failures{};
        u32 retry_at{};
    };

    const Workers m_workers;
    xr_vector<Slot> m_slots;
    xr_vector<u32> m_free;
    xr_vector<Ticket> m_open; // in the order they were asked
    xr_vector<Ticket> m_delivered;

    u32 enter(Agent& agent);
    void leave(u32 slot);
    bool ask(u32 slot, const void* key, u32 now);
    void open(u32 slot, const void* key, Outcome so_far);
    void give_up(u32 slot);
};

// Who asks: one question at a time, the last one counts.
class Agent
{
public:
    Agent(Service& service, const Patience& patience);
    Agent(const Agent&) = delete;
    virtual ~Agent();

    // False when it is not heard: it rests after its failures. `key` is the creature.
    bool ask(const void* key, u32 now) { return m_service.ask(m_slot, key, now); }
    // The first slice was done past the service, on the game thread: the workers go on from there, whatever it failed at
    // before.
    void carry_on(const void* key) { m_service.open(m_slot, key, Outcome::More); }
    void give_up() { m_service.give_up(m_slot); }
    bool waits() const;
    // Slices of the work are done and more are to come.
    bool is_under_way() const;
    // The ticket of the last question.
    Ticket ticket() const { return {m_slot, m_service.m_slots[m_slot].generation}; }

    const Patience& patience() const { return m_patience; }
    void patience(const Patience& patience) { m_patience = patience; }
    // What it failed at is no more: another goal, other ground.
    void forget_failures();
    // A search was done past the service, on the game thread.
    void count(bool found, u32 now);

    // The workers' entry.
    void work() { m_outcome = solve(m_outcome == Outcome::Open); }

protected:
    // On a worker. Reads the game, writes what the answer needs and nothing the game reads. More: it is called again the
    // next frame, with `begins` off.
    virtual Outcome solve(bool begins) = 0;
    // On the game thread. The agent may ask the next question from here.
    virtual void answer(Outcome outcome) = 0;

private:
    friend class Service;

    Service& m_service;
    const u32 m_slot;
    Patience m_patience;
    Outcome m_outcome{Outcome::Open};
};
} // namespace Nav

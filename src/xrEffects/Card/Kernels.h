// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kernels of all effects there are. Those with the same code are one, whatever their constants are.
#pragma once

#include "Kernel.h"

#include <functional>
#include <span>

namespace effects::card
{
struct Kernels // of an emitter
{
    struct One
    {
        u32 kernel = no_slot;
        u32 constants = 0; // of its program, among the tables
        u32 words = 0; // of a record that it makes
    };
    One life;
    One cells; // of a grid, the birth of all of them
    u32 birth_constants = 0;
    std::vector<One> births, stages, looks;
    struct Sorting // of those a stage meets
    {
        u32 count = no_slot, place = no_slot;
        u32 row = 0; // words
    };
    std::vector<Sorting> sortings; // of each stage
    std::vector<Listener> listeners;
};
// Nothing when there is no room for its constants.
std::shared_ptr<const Kernels> make_kernels(const Effect& effect, u32 emitter);

// Everything the card has to know before it goes over a round.
u32 beginning();
// Of the tables of those that stages meet.
u32 emptying();
u32 summing();

u32 kernels_count();
std::span<const u32> code_of(u32 kernel); // for good
// Is called for each kernel there is and for every new one, on the thread that makes the effect. None: nobody is.
void on_kernels(std::function<void(u32 kernel)> told);
} // namespace effects::card

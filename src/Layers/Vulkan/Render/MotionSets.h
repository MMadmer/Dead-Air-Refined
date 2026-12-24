// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The motions of the models by the file they come from (docs/dead-air/ASSETS.md): the models that name one file share them.
#pragma once

#include "xrCore/Animation/SkeletonMotions.hpp"

#include <functional>

namespace xray::render::motion_sets
{
// From any thread: the motions of that name, those that are there or read from the file, or the ones inside a model. Empty:
// there are none in it.
[[nodiscard]] shared_motions of_file(const shared_str& name, pcstr file, const vecBones& bones);
[[nodiscard]] shared_motions of_model(const shared_str& name, IReader& model, const vecBones& bones);
// Whether the motions of that name are in the memory.
[[nodiscard]] bool here(const shared_str& name);
// The files of motions a model names, by the names of_file knows them by. False: it names none, its motions are its own.
bool each_named(IReader& model, const std::function<void(pcstr name)>& visit);

// The game thread's. Lets go of what no model uses: now and then, by its age and for the room; or all of it.
void sweep(u32 now_ms, size_t room, u32 keep_ms);
void clear();
[[nodiscard]] size_t bytes();
void dump();
} // namespace xray::render::motion_sets

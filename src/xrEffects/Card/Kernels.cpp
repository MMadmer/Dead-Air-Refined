// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Kernels.h"
#include "xrEffects/Play/Show.h"

#include "xrEffects/Program/Tables.h"

#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace effects::card
{
namespace
{
struct Known
{
    std::mutex lock;
    std::deque<std::vector<u32>> codes;
    std::unordered_map<std::string, u32> places;
    std::mutex telling;
    std::function<void(u32)> told;
};
Known& known()
{
    static Known all;
    return all;
}

u32 keep(std::vector<u32> code)
{
    Known& all = known();
    const std::scoped_lock tell(all.telling);
    u32 kernel;
    {
        const std::scoped_lock hold(all.lock);
        const auto [place, is_new] = all.places.try_emplace(std::string(reinterpret_cast<const char*>(code.data()), code.size() * sizeof(u32)), u32(all.codes.size()));
        kernel = place->second;
        if (!is_new)
            return kernel;
        all.codes.push_back(std::move(code));
    }
    if (all.told)
        all.told(kernel);
    return kernel;
}

std::optional<u32> keep_constants(const Program& program)
{
    if (program.constants.empty())
        return 0;
    return tables::put({reinterpret_cast<const float*>(program.constants.data()), program.constants.size()});
}
} // namespace

std::shared_ptr<const Kernels> make_kernels(const Effect& effect, const u32 emitter)
{
    const Emitter& of = effect.emitters[emitter];
    auto made = std::make_shared<Kernels>();
    bool fits = true;
    const auto constants_of = [&](const Program& program) {
        const auto at = keep_constants(program);
        fits &= at.has_value();
        return at.value_or(0);
    };
    if (of.grid)
        made->cells = {keep(make_cells(effect, emitter)), constants_of(of.spawn)};
    else
    {
        made->life = {keep(make_life(effect, emitter)), constants_of(of.update)};
        made->birth_constants = constants_of(of.spawn);
    }
    for (u32 i = 0; i < of.handlers.size(); ++i)
        made->births.push_back({keep(make_birth(effect, emitter, i)), constants_of(of.handlers[i].spawn)});
    for (u32 i = 0; i < of.stages.size(); ++i)
    {
        const Stage& stage = of.stages[i];
        made->stages.push_back({keep(make_stage(effect, emitter, i)), constants_of(stage.program)});
        Kernels::Sorting& sorting = made->sortings.emplace_back();
        if (stage.meets == Stage::Meets::Nobody)
            continue;
        sorting = {keep(make_counting(effect, stage)), keep(make_placing(effect, stage)), row_words(effect, stage)};
        emptying();
        summing();
    }
    for (u32 i = 0; i < of.renderers.size(); ++i)
        made->looks.push_back({keep(make_look(effect, emitter, i)), constants_of(of.renderers[i].program), u32(cells_of(of.renderers[i].shown).size())});
    made->listeners = listeners_of(effect, emitter);
    beginning();
    return fits ? made : nullptr;
}

u32 beginning()
{
    static const u32 kernel = keep(make_beginning());
    return kernel;
}

u32 emptying()
{
    static const u32 kernel = keep(make_emptying());
    return kernel;
}

u32 summing()
{
    static const u32 kernel = keep(make_summing());
    return kernel;
}

u32 kernels_count()
{
    Known& all = known();
    const std::scoped_lock hold(all.lock);
    return u32(all.codes.size());
}

std::span<const u32> code_of(const u32 kernel)
{
    Known& all = known();
    const std::scoped_lock hold(all.lock);
    return all.codes[kernel];
}

void on_kernels(std::function<void(u32)> told)
{
    Known& all = known();
    const std::scoped_lock tell(all.telling);
    all.told = std::move(told);
    if (all.told)
        for (u32 i = 0, count = kernels_count(); i < count; ++i)
            all.told(i);
}
} // namespace effects::card

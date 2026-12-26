// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Bank.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrEffects/Compile/Compiler.h"

#include <algorithm>
#include <chrono>
#include <format>

namespace effects
{
namespace
{
// Folders are parted by either slash, and the names of files are lower.
std::string file_name(const std::string_view name)
{
    std::string made(name);
    std::ranges::transform(made, made.begin(), [](const char c) { return c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    return made;
}

std::string_view stem(const std::string_view name) { return name.substr(name.rfind('/') + 1); }
constexpr std::string_view extension = ".effect";
} // namespace

Bank::Bank(Reader reader, classic::Definitions old, std::function<void(const std::string&)> say)
    : m_shelf(std::move(reader)), m_old(std::move(old)), m_say(std::move(say))
{}

Bank::~Bank()
{
    for (u32 jobs = m_jobs; jobs; jobs = m_jobs)
        m_jobs.wait(jobs);
}

void Bank::tell(const std::vector<Problem>& problems) const
{
    for (const Problem& problem : problems)
        m_say(to_text(problem));
}

Bank::Entry& Bank::entry(const std::string_view name, const bool local)
{
    std::string key(name);
    if (local)
        key += '\n';
    const std::scoped_lock lock(m_lock);
    auto& known = m_entries[key];
    if (!known)
    {
        known = std::make_unique<Entry>();
        known->name = name;
        known->local = local;
    }
    return *known;
}

std::shared_ptr<Effect> Bank::effect_of(const Entry& entry)
{
    std::vector<Problem> problems;
    std::shared_ptr<Effect> effect;
    const std::string name = file_name(entry.name);
    const auto compiled = [&](const std::string& file, const std::string_view wanted) {
        Library library(m_shelf.standard(problems), m_shelf.reader());
        gather(library, file, m_shelf, problems);
        if (std::ranges::any_of(problems, [](const Problem& problem) { return !problem.warning; }))
            return;
        const SourceFile& source = *library.files().back();
        auto text = std::ranges::find(source.effects, wanted, &Block::name);
        if (text == source.effects.end() && stem(name) == wanted && file == name + std::string(extension))
            text = source.effects.begin();
        if (text == source.effects.end())
        {
            problems.push_back({file, {}, std::format("there is no effect '{}'", wanted)});
            return;
        }
        effect = compile(*text, file, library, problems);
        if (!effect)
            return;
        // An effect of the same file is played by its name alone.
        const std::string own = file.substr(0, file.size() - extension.size());
        for (auto& [child, gives] : effect->children)
            if (std::ranges::find(source.effects, child, &Block::name) != source.effects.end())
                child = own + "/" + child;
    };

    const size_t slash = name.rfind('/');
    if (const std::string file = name + std::string(extension); m_shelf.take(file, problems))
        compiled(file, stem(name));
    else if (const std::string folder = slash == name.npos ? std::string() : name.substr(0, slash) + std::string(extension);
             !folder.empty() && m_shelf.take(folder, problems))
        compiled(folder, stem(name));
    else
    {
        std::string why, text;
        {
            const std::shared_lock lock(m_old_lock);
            const auto own = m_written.find(entry.name);
            text = own != m_written.end() ? own->second : classic::written(m_old, entry.name, entry.local, why);
        }
        if (text.empty())
        {
            m_say(std::format("There is no effect '{}'{}{}", entry.name, why.empty() ? "" : ": ", why));
            return nullptr;
        }
        SourceFile source = parse(entry.name, text, problems);
        Library library(m_shelf.standard(problems), m_shelf.reader());
        for (const std::string& used : source.uses)
            gather(library, used, m_shelf, problems);
        const auto whole = std::make_shared<const SourceFile>(std::move(source));
        library.add(whole);
        if (std::ranges::none_of(problems, [](const Problem& problem) { return !problem.warning; }))
            effect = compile(whole->effects.front(), entry.name, library, problems);
    }
    tell(problems);
    return effect;
}

void Bank::make(Entry& entry)
{
    const auto from = std::chrono::steady_clock::now();
    const std::shared_ptr<Effect> effect = effect_of(entry);
    if (effect)
    {
        effect->name = entry.name;
        // What its particles play has to be there when they play it.
        for (const Effect::Child& child : effect->children)
            if (!child.name.empty())
                prepare(child.name);
        ++m_made;
    }
    entry.effect = effect;
    m_microseconds += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count();
    entry.state = effect ? Making::Ready : Making::Absent;
    entry.state.notify_all();
}

Making Bank::prepare(const std::string_view name, const bool local)
{
    Entry& it = entry(name, local);
    if (it.state != Making::Asked || it.begun)
        return it.state;
    ++m_jobs;
    TaskScheduler->AddJob(JobPriority::High, "Effects: making", [this, &it] {
        if (!it.begun.exchange(true))
            make(it);
        if (!--m_jobs)
            m_jobs.notify_all();
    });
    return it.state;
}

std::shared_ptr<const Effect> Bank::find(const std::string_view name, const bool local)
{
    Entry& it = entry(name, local);
    if (it.state == Making::Asked)
    {
        if (!it.begun.exchange(true))
            make(it);
        else
            it.state.wait(Making::Asked);
    }
    return it.effect;
}

void Bank::write(std::string name, std::string text)
{
    const std::unique_lock lock(m_old_lock);
    m_written.try_emplace(std::move(name), std::move(text));
}

std::optional<float> Bank::limit(const std::string_view name)
{
    const std::shared_lock lock(m_old_lock);
    return m_old.sprite(name) || m_old.group(name) ? std::optional(m_old.limit(name)) : std::nullopt;
}

bool Bank::is_endless(const std::string_view name)
{
    if (const auto seconds = limit(name))
        return *seconds <= 0;
    const auto effect = find(name);
    return effect && !effect->ends;
}

void Bank::leave_out(std::vector<std::string> names)
{
    const std::unique_lock lock(m_old_lock);
    m_old.leave_out(std::move(names));
}

std::vector<std::pair<std::shared_ptr<const Effect>, std::shared_ptr<const Effect>>> Bank::reread()
{
    for (u32 jobs = m_jobs; jobs; jobs = m_jobs)
        m_jobs.wait(jobs);
    m_shelf.forget();
    std::vector<Entry*> entries;
    {
        const std::scoped_lock lock(m_lock);
        for (const auto& [key, entry] : m_entries)
            if (entry->state != Making::Asked)
                entries.push_back(entry.get());
    }
    std::vector<std::shared_ptr<const Effect>> before(entries.size());
    xr_parallel_for("Effects: making again", TaskRange<size_t>(0, entries.size(), 1), [&](const TaskRange<size_t>& range) {
        for (size_t i = range.begin(); i < range.end(); ++i)
        {
            before[i] = entries[i]->effect;
            if (auto now = effect_of(*entries[i]))
            {
                now->name = entries[i]->name;
                for (const Effect::Child& child : now->children)
                    if (!child.name.empty())
                        prepare(child.name);
                entries[i]->effect = std::move(now);
                entries[i]->state = Making::Ready;
            }
        }
    });
    std::vector<std::pair<std::shared_ptr<const Effect>, std::shared_ptr<const Effect>>> changed;
    for (size_t i = 0; i < entries.size(); ++i)
        if (before[i] && before[i] != entries[i]->effect)
            changed.emplace_back(std::move(before[i]), entries[i]->effect);
    return changed;
}
} // namespace effects

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Library.h"

#include <algorithm>
#include <format>

namespace effects
{
void Library::add(std::shared_ptr<const SourceFile> file)
{
    for (const Module& module : file->modules)
        m_modules.insert_or_assign(module.name, &module);
    for (const Function& function : file->functions)
        m_functions.insert_or_assign(function.name, &function);
    m_files.push_back(std::move(file));
}

namespace
{
constexpr std::string_view standard_folder = "library/";
}

const Module* Library::module(const std::string_view name, const std::string_view for_file) const
{
    if (m_standard && for_file.starts_with(standard_folder))
        if (const Module* const own = m_standard->module(name))
            return own;
    if (const auto found = m_modules.find(name); found != m_modules.end())
        return found->second;
    return m_standard ? m_standard->module(name) : nullptr;
}

const Function* Library::function(const std::string_view name, const std::string_view for_file) const
{
    if (m_standard && for_file.starts_with(standard_folder))
        if (const Function* const own = m_standard->function(name))
            return own;
    if (const auto found = m_functions.find(name); found != m_functions.end())
        return found->second;
    return m_standard ? m_standard->function(name) : nullptr;
}

bool Library::has(const std::string_view file) const
{
    return std::ranges::any_of(m_files, [&](const auto& known) { return known->name == file; }) || (m_standard && m_standard->has(file));
}

const Block* Library::emitter(const std::string_view name, const std::string_view kind) const
{
    const size_t slash = name.rfind('/');
    const std::string_view file = slash == name.npos ? std::string_view() : name.substr(0, slash);
    const std::string_view own = slash == name.npos ? name : name.substr(slash + 1);
    for (auto source = m_files.rbegin(); source != m_files.rend(); ++source)
    {
        if (!file.empty() && (*source)->name != file)
            continue;
        for (const Block& effect : (*source)->effects)
            for (const Block& block : effect.blocks)
                if (block.kind == kind && block.name == own)
                    return &block;
    }
    return nullptr;
}

const Block* Library::named(std::vector<Block> SourceFile::* const blocks, const std::string_view name) const
{
    for (auto source = m_files.rbegin(); source != m_files.rend(); ++source)
        for (const Block& block : (**source).*blocks)
            if (block.name == name)
                return &block;
    return nullptr;
}

const Block* Library::channel(const std::string_view name) const { return named(&SourceFile::channels, name); }
const Block* Library::kind(const std::string_view name) const { return named(&SourceFile::kinds, name); }

std::shared_ptr<const SourceFile> Shelf::take(const std::string_view file, std::vector<Problem>& problems)
{
    const std::scoped_lock lock(m_lock);
    if (const auto known = m_files.find(file); known != m_files.end())
        return known->second;
    const auto text = m_reader(file);
    auto read = text ? std::make_shared<const SourceFile>(parse(file, *text, problems)) : nullptr;
    m_files.emplace(file, read);
    return read;
}

void Shelf::put(std::shared_ptr<const SourceFile> file)
{
    const std::scoped_lock lock(m_lock);
    m_files.insert_or_assign(file->name, std::move(file));
}

std::shared_ptr<const Library> Shelf::standard(std::vector<Problem>& problems)
{
    {
        const std::scoped_lock lock(m_lock);
        if (m_standard)
            return m_standard;
    }
    const auto made = std::make_shared<Library>();
    gather(*made, "library/standard.effect", *this, problems);
    const std::scoped_lock lock(m_lock);
    if (!m_standard)
        m_standard = made;
    return m_standard;
}

void Shelf::forget()
{
    const std::scoped_lock lock(m_lock);
    m_files.clear();
    m_standard = nullptr;
}

void gather(Library& library, const std::string_view file, Shelf& shelf, std::vector<Problem>& problems)
{
    if (library.has(file))
        return;
    auto source = shelf.take(file, problems);
    if (!source)
    {
        problems.push_back({std::string(file), {}, "there is no such file"});
        return;
    }
    for (const std::string& used : source->uses)
        gather(library, used, shelf, problems);
    library.add(std::move(source));
}
} // namespace effects

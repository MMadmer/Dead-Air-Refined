// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Library.h"

#include <algorithm>
#include <format>
#include <set>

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

// Its own effect comes first, then its file and those before it, which are those it uses: what is written later under the same
// name is nothing to it.
const Block* Library::model_of(const Block& text) const
{
    const std::string_view whole = std::string_view(text.name).substr(text.name.find(" like ") + 6);
    const size_t slash = whole.rfind('/');
    const std::string_view file = slash == whole.npos ? std::string_view() : whole.substr(0, slash);
    const std::string_view name = slash == whole.npos ? whole : whole.substr(slash + 1);
    const auto in = [&](const Block& effect, const bool written_alone) -> const Block* {
        const Block* found = nullptr;
        for (const Block& block : effect.blocks)
            if (const std::string_view own = std::string_view(block.name).substr(0, written_alone ? block.name.npos : block.name.find(" like "));
                block.kind == text.kind && &block != &text && own == name)
                found = &block;
        return found;
    };
    const auto is_of = [&](const Block& effect) { return !effect.blocks.empty() && &text >= effect.blocks.data() && &text <= &effect.blocks.back(); };
    auto source = m_files.rbegin();
    while (source != m_files.rend() && std::ranges::none_of((*source)->effects, is_of))
        ++source;
    const auto own = source;
    if (source == m_files.rend())
        source = m_files.rbegin();
    else if (file.empty())
        if (const Block* const found = in(*std::ranges::find_if((*source)->effects, is_of), false))
            return found;
    for (; source != m_files.rend(); ++source)
        if (file.empty() || (*source)->name == file)
            for (const Block& effect : (*source)->effects)
                if (const Block* const found = in(effect, source == own))
                    return found;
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

// Files may use one another: what is being gathered already is not begun again.
static void gather(Library& library, const std::string_view file, Shelf& shelf, std::vector<Problem>& problems, std::set<std::string, std::less<>>& begun)
{
    if (library.has(file) || !begun.emplace(file).second)
        return;
    auto source = shelf.take(file, problems);
    if (!source)
    {
        problems.push_back({std::string(file), {}, "there is no such file"});
        return;
    }
    for (const std::string& used : source->uses)
        gather(library, used, shelf, problems, begun);
    library.add(std::move(source));
}

void gather(Library& library, const std::string_view file, Shelf& shelf, std::vector<Problem>& problems)
{
    std::set<std::string, std::less<>> begun;
    gather(library, file, shelf, problems, begun);
}
} // namespace effects

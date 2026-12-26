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

const Module* Library::module(const std::string_view name) const
{
    const auto found = m_modules.find(name);
    return found == m_modules.end() ? nullptr : found->second;
}

const Function* Library::function(const std::string_view name) const
{
    const auto found = m_functions.find(name);
    return found == m_functions.end() ? nullptr : found->second;
}

const Block* Library::emitter(const std::string_view name) const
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
                if (block.kind == "emitter" && block.name == own)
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

void gather(Library& library, const std::string_view file, const Reader& reader, std::vector<Problem>& problems)
{
    if (std::ranges::any_of(library.files(), [&](const auto& known) { return known->name == file; }))
        return;
    const auto text = reader(file);
    if (!text)
    {
        problems.push_back({std::string(file), {}, "there is no such file"});
        return;
    }
    auto source = std::make_shared<SourceFile>(parse(file, *text, problems));
    for (const std::string& used : source->uses)
        gather(library, used, reader, problems);
    library.add(std::move(source));
}
} // namespace effects

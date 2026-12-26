// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The modules, functions and emitters an effect may be made of: those of its own file, of the files it uses, and the
// engine's own, which every effect has.
#pragma once

#include "xrEffects/Language/Syntax.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>

namespace effects
{
// The text of a file by its name; nothing when there is no such file.
using Reader = std::function<std::optional<std::string>(std::string_view file)>;

class Library
{
    std::vector<std::shared_ptr<const SourceFile>> m_files;
    std::map<std::string, const Module*, std::less<>> m_modules;
    std::map<std::string, const Function*, std::less<>> m_functions;

    const Block* named(std::vector<Block> SourceFile::*blocks, std::string_view name) const;

public:
    // A name that is there already means the newer one from then on.
    void add(std::shared_ptr<const SourceFile> file);

    const Module* module(std::string_view name) const;
    const Function* function(std::string_view name) const;
    // "file/emitter", or an emitter of any of the files by its name alone.
    const Block* emitter(std::string_view name) const;
    const Block* channel(std::string_view name) const;
    const Block* kind(std::string_view name) const;
    std::span<const std::shared_ptr<const SourceFile>> files() const { return m_files; }
};

// Files that are read once for all who use them. Any thread.
class Shelf
{
    Reader m_reader;
    std::mutex m_lock;
    std::map<std::string, std::shared_ptr<const SourceFile>, std::less<>> m_files;

public:
    explicit Shelf(Reader reader) : m_reader(std::move(reader)) {}

    // Null when there is no such file. What is wrong with it is told to who takes it first.
    std::shared_ptr<const SourceFile> take(std::string_view file, std::vector<Problem>& problems);
    void put(std::shared_ptr<const SourceFile> file);
    // They are read again when they are asked for.
    void forget();
};

// The files a file uses, and those they use, each once and before the one that names it.
void gather(Library& library, std::string_view file, Shelf& shelf, std::vector<Problem>& problems);
void gather(Library& library, std::string_view file, const Reader& reader, std::vector<Problem>& problems);
} // namespace effects

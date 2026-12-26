// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Module.h"

#include <algorithm>
#include <bit>

namespace effects::card
{
namespace
{
constexpr u32 magic = 0x07230203, version = 0x00010500; // SPIR-V 1.5
constexpr u32 capability_shader = 1;
constexpr u32 compute = 5;    // execution model
constexpr u32 local_size = 17; // execution mode
constexpr u32 built_in = 11;  // decoration

void append(std::vector<u32>& to, const std::vector<u32>& from) { to.insert(to.end(), from.begin(), from.end()); }
} // namespace

void Module::write(std::vector<u32>& to, const Do what, const std::span<const u32> operands)
{
    to.push_back(u32(operands.size() + 1) << 16 | u32(what));
    to.insert(to.end(), operands.begin(), operands.end());
}

Module::Module() : m_math(make_id()), m_void(type(Do::TypeVoid, {})), m_function(type(Do::TypeFunction, {m_void})),
    truth(type(Do::TypeBool, {})), word(type(Do::TypeInt, {32, 0})), number(type(Do::TypeFloat, {32}))
{
    allow(capability_shader);
}

void Module::allow(const u32 capability) { write(m_capabilities, Do::Capability, {&capability, 1}); }

void Module::decorate(const Id target, const std::initializer_list<u32> what)
{
    std::vector<u32> all{target};
    all.insert(all.end(), what);
    write(m_decorations, Do::Decorate, all);
}

void Module::decorate_member(const Id structure, const u32 member, const std::initializer_list<u32> what)
{
    std::vector<u32> all{structure, member};
    all.insert(all.end(), what);
    write(m_decorations, Do::MemberDecorate, all);
}

Id Module::known(const Do what, const Id type, const std::span<const u32> operands)
{
    std::vector<u32> key{u32(what), type};
    key.insert(key.end(), operands.begin(), operands.end());
    Id& id = m_known[std::move(key)];
    if (id)
        return id;
    id = make_id();
    std::vector<u32> all;
    if (type)
        all.push_back(type);
    all.push_back(id);
    all.insert(all.end(), operands.begin(), operands.end());
    write(m_globals, what, all);
    return id;
}

Id Module::type(const Do what, const std::initializer_list<u32> operands) { return known(what, {}, {operands.begin(), operands.size()}); }

Id Module::new_type(const Do what, const std::initializer_list<u32> operands)
{
    std::vector<u32> all{make_id()};
    all.insert(all.end(), operands);
    write(m_globals, what, all);
    return Id(all[0]);
}

Id Module::pointer(const Storage storage, const Id to) { return type(Do::TypePointer, {u32(storage), to}); }
Id Module::bits(const u32 value) { return known(Do::Constant, word, {&value, 1}); }

Id Module::real(const float value)
{
    const u32 its = std::bit_cast<u32>(value);
    return known(Do::Constant, number, {&its, 1});
}

Id Module::yes_or_no(const bool value) { return known(value ? Do::ConstantTrue : Do::ConstantFalse, truth, {}); }
Id Module::null(const Id type) { return known(Do::ConstantNull, type, {}); }

Id Module::global(const Storage storage, const Id type, const Id initial)
{
    const u32 all[]{pointer(storage, type), make_id(), u32(storage), initial};
    write(m_globals, Do::Variable, {all, initial ? 4u : 3u});
    m_interface.push_back(all[1]);
    return Id(all[1]);
}

Id Module::input(const Id type, const u32 which)
{
    const Id made = global(Storage::Input, type);
    decorate(made, {built_in, which});
    return made;
}

Id Module::variable(const Id type)
{
    const u32 all[]{pointer(Storage::Function, type), make_id(), u32(Storage::Function)};
    write(m_variables, Do::Variable, all);
    return Id(all[1]);
}

Id Module::op(const Do what, const Id type, const std::initializer_list<u32> operands)
{
    const Id id = make_id();
    m_code.push_back(u32(operands.size() + 3) << 16 | u32(what));
    m_code.push_back(type);
    m_code.push_back(id);
    m_code.insert(m_code.end(), operands);
    return id;
}

void Module::run(const Do what, const std::initializer_list<u32> operands) { write(m_code, what, {operands.begin(), operands.size()}); }

Id Module::math(const Math what, const Id type, const std::initializer_list<u32> operands)
{
    const Id id = make_id();
    m_code.push_back(u32(operands.size() + 5) << 16 | u32(Do::ExtInst));
    m_code.push_back(type);
    m_code.push_back(id);
    m_code.push_back(m_math);
    m_code.push_back(u32(what));
    m_code.insert(m_code.end(), operands);
    return id;
}

std::vector<u32> Module::finish(const u32 group)
{
    const Id shader = make_id();
    const u32 begin = make_id();
    std::vector<u32> all{magic, version, 0, 0, 0};
    append(all, m_capabilities);
    // Texts are words, their bytes from the lowest up, ended by a zero.
    const auto text = [](std::vector<u32>& to, const std::string_view what) {
        const size_t at = to.size();
        to.resize(at + what.size() / 4 + 1, 0);
        std::memcpy(to.data() + at, what.data(), what.size());
    };
    std::vector<u32> operands{m_math};
    text(operands, "GLSL.std.450");
    write(all, Do::ExtInstImport, operands);
    const u32 model[]{0, 1}; // logical addresses, the memory model of GLSL
    write(all, Do::MemoryModel, model);
    operands = {compute, shader};
    text(operands, "main");
    append(operands, m_interface);
    write(all, Do::EntryPoint, operands);
    const u32 size[]{shader, local_size, group, 1, 1};
    write(all, Do::ExecutionMode, size);
    append(all, m_decorations);
    append(all, m_globals);
    const u32 function[]{m_void, shader, 0, m_function};
    write(all, Do::Function, function);
    write(all, Do::Label, {&begin, 1});
    append(all, m_variables);
    append(all, m_code);
    write(all, Do::Return, {});
    write(all, Do::FunctionEnd, {});
    all[3] = m_next;
    return all;
}
} // namespace effects::card

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Writes the instructions of an x64 processor with AVX2 that Native.cpp needs.
#pragma once

#include "xrCore/xrCore.h"

#include <cstring>
#include <vector>

namespace effects::x64
{
enum Gpr : u8
{
    rax,
    rcx,
    rdx,
    rbx,
    rsp,
    rbp,
    rsi,
    rdi,
    r8,
    r9,
    r10,
    r11,
    no_index = 0xff,
};
using Ymm = u8;

// [base + index + offset]
struct Memory
{
    Gpr base;
    Gpr index = no_index;
    s32 offset = 0;
};

// What stands in front of an opcode: the last 66, F3 or F2, and the map it is of.
enum class Form : u8
{
    Ps0F,     // none, 0F
    Int0F,    // 66, 0F
    Rep0F,    // F3, 0F
    Int0F38,  // 66, 0F 38
    Int0F3A,  // 66, 0F 3A
};

class Assembler
{
    std::vector<u8> m_bytes;

    void byte(const u32 value) { m_bytes.push_back(u8(value)); }
    void four(const s32 value)
    {
        const size_t at = m_bytes.size();
        m_bytes.resize(at + 4);
        std::memcpy(&m_bytes[at], &value, 4);
    }

    void vex(const Form form, const u8 reg, const u8 second, const u8 base, const u8 index, const bool wide)
    {
        constexpr u8 maps[]{1, 1, 1, 2, 3}, prefixes[]{0, 1, 2, 1, 1};
        byte(0xc4);
        byte((reg < 8 ? 0x80 : 0) | (index < 8 ? 0x40 : 0) | (base < 8 ? 0x20 : 0) | maps[u32(form)]);
        byte((~second & 15) << 3 | (wide ? 4 : 0) | prefixes[u32(form)]);
    }

    void address(const u8 reg, const Memory& at)
    {
        const u8 field = u8((reg & 7) << 3);
        const bool near = at.offset >= -128 && at.offset < 128;
        const u8 mode = near ? 0x40 : 0x80;
        if (at.index != no_index || (at.base & 7) == rsp)
        {
            byte(mode | field | 4);
            byte(((at.index == no_index ? 4 : at.index & 7) << 3) | (at.base & 7));
        }
        else
            byte(mode | field | (at.base & 7));
        if (near)
            byte(u8(at.offset));
        else
            four(at.offset);
    }

public:
    std::vector<u8>& bytes() { return m_bytes; }
    size_t here() const { return m_bytes.size(); }

    // reg, second, third (a register or memory); wide is 256 bits
    void op(const Form form, const u8 code, const u8 reg, const u8 second, const Ymm third, const bool wide = true)
    {
        vex(form, reg, second, third, 0, wide);
        byte(code);
        byte(0xc0 | (reg & 7) << 3 | (third & 7));
    }
    void op(const Form form, const u8 code, const u8 reg, const u8 second, const Memory& third, const bool wide = true)
    {
        vex(form, reg, second, third.base, third.index == no_index ? 0 : third.index, wide);
        byte(code);
        address(reg, third);
    }
    void number(const u8 value) { byte(value); } // the last byte of an instruction that has one

    void ret() { byte(0xc3); }
    void vzeroupper()
    {
        byte(0xc5);
        byte(0xf8);
        byte(0x77);
    }

    // mov to, [from + offset], 64 bits
    void load(const Gpr to, const Gpr from, const s32 offset)
    {
        byte(0x48 | (to >= 8 ? 4 : 0) | (from >= 8 ? 1 : 0));
        byte(0x8b);
        address(to, {from, no_index, offset});
    }
    void clear(const Gpr r)
    {
        if (r >= 8)
            byte(0x45);
        byte(0x31);
        byte(0xc0 | (r & 7) << 3 | (r & 7));
    }
    void add(const Gpr r, const s32 value)
    {
        byte(0x48 | (r >= 8 ? 1 : 0));
        byte(0x81);
        byte(0xc0 | (r & 7));
        four(value);
    }
    // cmp r, [from + offset], 64 bits
    void compare(const Gpr r, const Gpr from, const s32 offset)
    {
        byte(0x48 | (r >= 8 ? 4 : 0) | (from >= 8 ? 1 : 0));
        byte(0x3b);
        address(r, {from, no_index, offset});
    }
    void jump_below(const size_t to)
    {
        byte(0x0f);
        byte(0x82);
        four(s32(to) - s32(here() + 4));
    }
    void align(const size_t by)
    {
        // The long no-operations every x64 processor knows.
        static constexpr u8 nothing[9][9]{{0x90}, {0x66, 0x90}, {0x0f, 0x1f, 0x00}, {0x0f, 0x1f, 0x40, 0x00},
            {0x0f, 0x1f, 0x44, 0x00, 0x00}, {0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00}, {0x0f, 0x1f, 0x80, 0, 0, 0, 0},
            {0x0f, 0x1f, 0x84, 0, 0, 0, 0, 0}, {0x66, 0x0f, 0x1f, 0x84, 0, 0, 0, 0, 0}};
        for (size_t left = (by - here() % by) % by; left;)
        {
            const size_t length = std::min<size_t>(left, 9);
            m_bytes.insert(m_bytes.end(), nothing[length - 1], nothing[length - 1] + length);
            left -= length;
        }
    }
};
} // namespace effects::x64

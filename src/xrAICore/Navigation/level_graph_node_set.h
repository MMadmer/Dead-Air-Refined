// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Nodes of a level that lie together, a bit for each: the ground a restrictor covers, a border.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <bit>

namespace LevelGraph
{
class CNodeSet
{
public:
    static constexpr u32 WordNodes = 64;

    bool operator[](const u32 id) const
    {
        const u32 place = id / PieceNodes - m_first; // that of a node before the first piece is past them all
        return place < m_places.size() && m_pieces[m_places[place]][id % PieceNodes / WordNodes] & bit(id);
    }
    // The nodes from 64 times the number on.
    u64 word(const u32 number) const
    {
        const u32 place = number / PieceWords - m_first;
        return place < m_places.size() ? m_pieces[m_places[place]][number % PieceWords] : 0;
    }
    bool empty() const { return m_places.empty(); }

    void add(const u32 id) { piece(id / PieceNodes)[id % PieceNodes / WordNodes] |= bit(id); }
    void add(const CNodeSet& others)
    {
        others.for_words([this](const u32 word, const u64 bits) { piece(word / PieceWords)[word % PieceWords] |= bits; });
    }

    // Calls `found` with the number of every word that has a node, and with its bits.
    template <typename F>
    void for_words(const F& found) const
    {
        for (u32 place = 0; place < m_places.size(); ++place)
            for (u32 word = 0; word < PieceWords; ++word)
                if (const u64 bits = m_pieces[m_places[place]][word])
                    found((m_first + place) * PieceWords + word, bits);
    }
    // With every node, in the order of their ids.
    template <typename F>
    void for_each(const F& found) const
    {
        for_words([&](const u32 word, u64 bits) {
            for (; bits; bits &= bits - 1)
                found(word * WordNodes + u32(std::countr_zero(bits)));
        });
    }

private:
    static constexpr u32 PieceWords = 8;
    static constexpr u32 PieceNodes = PieceWords * WordNodes;
    using Piece = std::array<u64, PieceWords>;

    u32 m_first{};
    xr_vector<u16> m_places; // of the pieces from the first on; those without a node share piece 0, which is empty
    xr_vector<Piece> m_pieces;

    static constexpr u64 bit(const u32 id) { return u64(1) << (id % WordNodes); }

    Piece& piece(const u32 number)
    {
        if (m_places.empty())
        {
            m_first = number;
            m_pieces.push_back(Piece{});
        }
        else if (number < m_first)
        {
            m_places.insert(m_places.begin(), m_first - number, 0);
            m_first = number;
        }
        if (number - m_first >= m_places.size())
            m_places.resize(number - m_first + 1);

        u16& place = m_places[number - m_first];
        if (!place)
        {
            VERIFY(m_pieces.size() <= u16(-1));
            place = u16(m_pieces.size());
            m_pieces.push_back(Piece{});
        }
        return m_pieces[place];
    }
};
} // namespace LevelGraph

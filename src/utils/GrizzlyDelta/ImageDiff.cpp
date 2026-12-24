// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ImageDiff.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>

namespace
{
using namespace ImagePatch;

// Suffix array by induced sorting (Nong, Zhang, Chan 2009). `text` holds values below `upper`.
std::vector<int> suffix_array(const std::vector<int>& text, int upper)
{
    const int size = static_cast<int>(text.size());
    std::vector<int> order(text.size());
    if (size < 2)
        return order;

    std::vector<bool> small(text.size());
    for (int index = size - 2; index >= 0; --index)
        small[index] = text[index] == text[index + 1] ? small[index + 1] : text[index] < text[index + 1];

    std::vector<int> largeStart(upper + 1);
    std::vector<int> smallStart(upper + 1);
    for (int index = 0; index != size; ++index)
    {
        if (!small[index])
            ++smallStart[text[index]];
        else
            ++largeStart[text[index] + 1];
    }
    for (int value = 0; value <= upper; ++value)
    {
        smallStart[value] += largeStart[value];
        if (value < upper)
            largeStart[value + 1] += smallStart[value];
    }

    const auto induce = [&](const std::vector<int>& seeds)
    {
        std::ranges::fill(order, -1);
        std::vector<int> place = smallStart;
        for (const int seed : seeds)
            if (seed != size)
                order[place[text[seed]]++] = seed;
        place = largeStart;
        order[place[text[size - 1]]++] = size - 1;
        for (int index = 0; index != size; ++index)
        {
            const int value = order[index];
            if (value >= 1 && !small[value - 1])
                order[place[text[value - 1]]++] = value - 1;
        }
        place = largeStart;
        for (int index = size - 1; index >= 0; --index)
        {
            const int value = order[index];
            if (value >= 1 && small[value - 1])
                order[--place[text[value - 1] + 1]] = value - 1;
        }
    };

    std::vector<int> number(text.size() + 1, -1);
    std::vector<int> seeds;
    for (int index = 1; index != size; ++index)
    {
        if (!small[index - 1] && small[index])
        {
            number[index] = static_cast<int>(seeds.size());
            seeds.push_back(index);
        }
    }
    induce(seeds);
    if (seeds.empty())
        return order;

    std::vector<int> sorted;
    sorted.reserve(seeds.size());
    for (const int value : order)
        if (number[value] != -1)
            sorted.push_back(value);
    std::vector<int> reduced(seeds.size());
    int names = 0;
    for (std::size_t index = 1; index != sorted.size(); ++index)
    {
        int left = sorted[index - 1];
        int right = sorted[index];
        const int leftEnd = number[left] + 1 < static_cast<int>(seeds.size()) ? seeds[number[left] + 1] : size;
        const int rightEnd = number[right] + 1 < static_cast<int>(seeds.size()) ? seeds[number[right] + 1] : size;
        bool same = leftEnd - left == rightEnd - right;
        if (same)
        {
            while (left < leftEnd && text[left] == text[right])
                ++left, ++right;
            same = left != size && right != size && text[left] == text[right];
        }
        if (!same)
            ++names;
        reduced[number[sorted[index]]] = names;
    }
    const std::vector<int> reducedOrder = suffix_array(reduced, names);
    for (std::size_t index = 0; index != seeds.size(); ++index)
        sorted[index] = seeds[reducedOrder[index]];
    induce(sorted);
    return order;
}

struct Target
{
    std::uint32_t field{};
    std::uint32_t address{};
    bool pointer{};
};

std::vector<Target> targets_of(Bytes file, const Image& image, const std::vector<Reference>& references)
{
    std::vector<Target> targets;
    targets.reserve(references.size());
    for (const Reference& reference : references)
    {
        Target target{.field = reference.offset, .pointer = reference.field == Field::Pointer};
        std::memcpy(&target.address, file.data() + reference.offset, 4);
        if (reference.field == Field::Relative)
        {
            const Section* section = image.AtOffset(reference.offset);
            target.address += section->address + (reference.offset - section->offset) + 4;
        }
        else if (target.pointer)
            target.address -= static_cast<std::uint32_t>(image.base);
        targets.push_back(target);
    }
    return targets;
}

// The file with every address replaced by a name of what stands there, so that two references to one
// thing look alike wherever the thing lies.
template <class Name>
std::vector<std::uint8_t> named(Bytes file, const std::vector<Target>& targets, const Name& name)
{
    std::vector<std::uint8_t> out(file.begin(), file.end());
    for (const Target& target : targets)
    {
        const std::uint32_t value = name(target.address) * 0x9e3779b1u;
        std::memcpy(out.data() + target.field, &value, 4);
        if (target.pointer)
            std::memcpy(out.data() + target.field + 4, &value, 4);
    }
    return out;
}

// A name when nothing is known yet: the first bytes there, without the addresses among them.
std::vector<std::uint8_t> named_by_content(Bytes file, const Image& image, const std::vector<Target>& targets)
{
    constexpr std::size_t NameBytes = 32;
    const std::vector<std::uint8_t> bare = named(file, targets, [](std::uint32_t) { return 0u; });
    return named(file, targets, [&](std::uint32_t address)
    {
        std::uint32_t offset = 0;
        std::uint32_t hash = 0x811c9dc5u;
        if (image.ToOffset(address, offset))
        {
            for (std::size_t index = offset, end = std::min(bare.size(), offset + NameBytes); index != end; ++index)
                hash = (hash ^ bare[index]) * 0x01000193u;
        }
        return hash;
    });
}

// The longest prefix of new[scan, ...) that stands somewhere in the old file.
class Finder
{
public:
    explicit Finder(const std::vector<std::uint8_t>& text) : m_text(text)
    {
        m_order = suffix_array(std::vector<int>(text.begin(), text.end()), 255);
    }

    std::uint32_t Find(const std::uint8_t* wanted, std::uint32_t size, std::uint32_t& position) const
    {
        std::size_t low = 0;
        std::size_t high = m_order.size() - 1;
        const std::uint32_t bounded = std::min(size, LongestCompare);
        while (high - low > 1)
        {
            const std::size_t middle = low + (high - low) / 2;
            const std::uint32_t start = static_cast<std::uint32_t>(m_order[middle]);
            const std::size_t count = std::min<std::size_t>(m_text.size() - start, bounded);
            (std::memcmp(m_text.data() + start, wanted, count) < 0 ? low : high) = middle;
        }
        const std::uint32_t left = Length(m_order[low], wanted, size);
        const std::uint32_t right = Length(m_order[high], wanted, size);
        position = static_cast<std::uint32_t>(m_order[left > right ? low : high]);
        return std::max(left, right);
    }

private:
    // Two suffixes alike this far are as good as equal, and runs of zeros would be compared for ever.
    static constexpr std::uint32_t LongestCompare = 4096;

    std::uint32_t Length(int start, const std::uint8_t* wanted, std::uint32_t size) const
    {
        const std::size_t limit = std::min<std::size_t>(m_text.size() - static_cast<std::size_t>(start), size);
        return static_cast<std::uint32_t>(
            std::mismatch(wanted, wanted + limit, m_text.data() + start).first - wanted);
    }

    const std::vector<std::uint8_t>& m_text;
    std::vector<int> m_order;
};

// Runs of the new file that are the old one with a few bytes changed (Percival 2003): a new match is
// taken only where it explains clearly more than going on with the last one, and the space between
// two is given to whichever matches it better.
std::vector<Run> find_runs(const std::vector<std::uint8_t>& before, const std::vector<std::uint8_t>& after)
{
    const Finder finder(before);
    const std::int64_t oldSize = static_cast<std::int64_t>(before.size());
    const std::int64_t newSize = static_cast<std::int64_t>(after.size());
    std::vector<Run> runs;
    std::int64_t scan = 0, length = 0, lastScan = 0, lastPosition = 0, lastShift = 0;
    std::uint32_t position = 0;
    const auto follows = [&](std::int64_t at)
    { return at + lastShift >= 0 && at + lastShift < oldSize && before[at + lastShift] == after[at]; };
    while (scan < newSize)
    {
        std::int64_t score = 0;
        std::int64_t scored = scan += length;
        for (; scan < newSize; ++scan)
        {
            length = finder.Find(after.data() + scan, static_cast<std::uint32_t>(newSize - scan), position);
            for (; scored < scan + length; ++scored)
                score += follows(scored);
            if ((length == score && length) || length > score + 8)
                break;
            score -= follows(scan);
        }
        if (length == score && scan != newSize)
            continue;

        std::int64_t forward = 0;
        for (std::int64_t index = 0, equal = 0, best = 0; lastScan + index < scan && lastPosition + index < oldSize;)
        {
            equal += before[lastPosition + index] == after[lastScan + index];
            ++index;
            if (equal * 2 - index > best * 2 - forward)
                best = equal, forward = index;
        }
        std::int64_t back = 0;
        if (scan < newSize)
        {
            for (std::int64_t index = 1, equal = 0, best = 0; scan >= lastScan + index && position >= index; ++index)
            {
                equal += before[position - index] == after[scan - index];
                if (equal * 2 - index > best * 2 - back)
                    best = equal, back = index;
            }
        }
        if (const std::int64_t overlap = lastScan + forward - (scan - back); overlap > 0)
        {
            std::int64_t split = 0;
            for (std::int64_t index = 0, balance = 0, best = 0; index != overlap; ++index)
            {
                balance += after[lastScan + forward - overlap + index] == before[lastPosition + forward - overlap + index];
                balance -= after[scan - back + index] == before[position - back + index];
                if (balance > best)
                    best = balance, split = index + 1;
            }
            forward += split - overlap;
            back -= split;
        }
        if (forward)
            runs.push_back({static_cast<std::uint32_t>(lastScan), static_cast<std::uint32_t>(lastPosition),
                static_cast<std::uint32_t>(forward)});
        lastScan = scan - back;
        lastPosition = position - back;
        lastShift = position - scan;
    }
    return runs;
}

// A run lies in one section of either file, or outside all of them, and is worth its record.
std::vector<Run> within_sections(const std::vector<Run>& runs, const Image& before, const Image& after)
{
    constexpr std::uint32_t Shortest = 8;
    const auto edges = [](const Image& image)
    {
        std::vector<std::uint32_t> out;
        for (const Section& section : image.sections)
        {
            out.push_back(section.offset);
            out.push_back(section.offset + section.fileSize);
        }
        std::ranges::sort(out);
        return out;
    };
    const std::vector<std::uint32_t> oldEdges = edges(before);
    const std::vector<std::uint32_t> newEdges = edges(after);
    const auto to_edge = [](const std::vector<std::uint32_t>& list, std::uint32_t offset)
    {
        const auto next = std::ranges::upper_bound(list, offset);
        return next == list.end() ? UINT32_MAX : *next - offset;
    };
    std::vector<Run> out;
    for (Run run : runs)
    {
        while (run.length)
        {
            const std::uint32_t length = std::min({run.length, to_edge(oldEdges, run.source), to_edge(newEdges, run.target)});
            if (length >= Shortest)
                out.push_back({run.target, run.source, length});
            run.target += length;
            run.source += length;
            run.length -= length;
        }
    }
    return out;
}

// Where a target really went, for the targets the runs send elsewhere: the storage without bytes in the
// file, and what was rewritten.
std::vector<Move> find_moves(Bytes before, Bytes after, const Image& oldImage, const Image& newImage,
    const std::vector<Reference>& references, const AddressMap& map, const std::vector<Run>& runs)
{
    struct Votes
    {
        std::map<std::int32_t, std::uint32_t> shifts;
        std::uint32_t right{};
    };
    std::map<std::uint32_t, Votes> targets;
    for (const Run& run : runs)
    {
        const Section* source = oldImage.AtOffset(run.source);
        const Section* target = newImage.AtOffset(run.target);
        if (!source || !target)
            continue;
        for (auto reference = std::ranges::lower_bound(references, run.source, {}, &Reference::offset);
             reference != references.end() && reference->offset + reference->Width() <= run.source + run.length; ++reference)
        {
            const std::uint32_t moved = run.target + (reference->offset - run.source);
            std::uint32_t was = 0;
            std::uint32_t is = 0;
            std::memcpy(&was, before.data() + reference->offset, 4);
            std::memcpy(&is, after.data() + moved, 4);
            if (reference->field == Field::Relative)
            {
                was += source->address + (reference->offset - source->offset) + 4;
                is += target->address + (moved - target->offset) + 4;
            }
            else if (reference->field == Field::Pointer)
            {
                was -= static_cast<std::uint32_t>(oldImage.base);
                is -= static_cast<std::uint32_t>(newImage.base);
            }
            Votes& votes = targets[was];
            if (is >= newImage.addressBegin && is < newImage.addressEnd)
                ++votes.shifts[static_cast<std::int32_t>(is - was)];
            votes.right += map(was) == is;
        }
    }

    std::vector<Move> moves;
    std::uint32_t fresh = 0;
    for (const auto& [address, votes] : targets)
    {
        const auto best = std::ranges::max_element(votes.shifts, {}, [](const auto& vote) { return vote.second; });
        const std::int32_t predicted = static_cast<std::int32_t>(map(address) - address);
        const bool wrong = best != votes.shifts.end() && best->first != predicted;
        // A target between two that moved alike goes along when that is right for it too.
        if (!moves.empty() && moves.back().shift == (wrong ? best->first : predicted) &&
            (fresh || address - (moves.back().address + moves.back().length) < 4096))
        {
            if (wrong)
                moves.back().length = address - moves.back().address + 1;
            continue;
        }
        fresh = 0;
        // Said once, a move costs about what the correction of two references does.
        if (wrong && best->second > votes.right + 1)
        {
            moves.push_back({address, 1, best->first});
            fresh = 1;
        }
    }
    return moves;
}
} // namespace

bool ImageDiff::Make(Bytes before, Bytes after, Streams& streams, std::string& error)
{
    Patch patch;
    Image oldImage;
    if (!ParseImage(before, oldImage) || !ParseImage(after, patch.after))
    {
        error = "not a program";
        return false;
    }
    patch.oldSize = static_cast<std::uint32_t>(before.size());
    patch.newSize = static_cast<std::uint32_t>(after.size());

    // The relocation table is written anew, so its bytes do not count when the files are compared.
    std::vector<std::uint8_t> wanted(after.begin(), after.end());
    std::vector<std::uint32_t> oldRelocated;
    std::vector<std::uint32_t> newRelocated;
    std::uint32_t table = 0;
    patch.writesRelocations = ReadRelocations(before, oldImage, oldRelocated) &&
        ReadRelocations(after, patch.after, newRelocated) && patch.after.ToOffset(patch.after.relocations, table);

    if (patch.writesRelocations)
        std::fill_n(wanted.begin() + table, patch.after.relocationsSize, std::uint8_t{});

    const std::vector<Reference> oldReferences = FindReferences(before, oldImage);
    const std::vector<Target> oldTargets = targets_of(before, oldImage, oldReferences);
    const std::vector<Target> newTargets = targets_of(after, patch.after, FindReferences(after, patch.after));
    const auto compare = [&](const std::vector<std::uint8_t>& oldNamed, std::vector<std::uint8_t> newNamed)
    {
        if (patch.writesRelocations)
            std::fill_n(newNamed.begin() + table, patch.after.relocationsSize, std::uint8_t{});
        patch.runs = within_sections(find_runs(oldNamed, newNamed), oldImage, patch.after);
        if (patch.writesRelocations)
            std::erase_if(patch.runs, [&](const Run& run)
            { return run.target + run.length > table && run.target < table + patch.after.relocationsSize; });
    };
    compare(named_by_content(before, oldImage, oldTargets), named_by_content(after, patch.after, newTargets));
    // Then a thing is named by its place in the old file, as far as the last comparison found it.
    constexpr unsigned Passes = 2;
    for (unsigned pass = 0; pass != Passes; ++pass)
    {
        std::vector<Run> back;
        back.reserve(patch.runs.size());
        for (const Run& run : patch.runs)
            back.push_back({run.source, run.target, run.length});
        AddressMap origin;
        origin.Build(patch.after, oldImage, back, {});
        compare(named(before, oldTargets, [](std::uint32_t address) { return address; }), named(after, newTargets, origin));
    }

    AddressMap map;
    map.Build(oldImage, patch.after, patch.runs, {});
    patch.moves = find_moves(before, after, oldImage, patch.after, oldReferences, map, patch.runs);
    map.Build(oldImage, patch.after, patch.runs, patch.moves);

    std::vector<std::uint8_t> built(after.size());
    std::uint32_t position = 0;
    const auto extra = [&](std::uint32_t end)
    {
        streams[StreamExtra].insert(streams[StreamExtra].end(), wanted.begin() + position, wanted.begin() + end);
        std::copy(wanted.begin() + position, wanted.begin() + end, built.begin() + position);
    };
    for (const Run& run : patch.runs)
    {
        extra(run.target);
        MoveRun(before, oldImage, patch.after, oldReferences, map, run, built);
        position = run.target + run.length;
    }
    extra(patch.newSize);

    WriteControl(patch, streams);
    std::uint32_t last = 0;
    for (std::uint32_t index = 0; index != patch.newSize;)
    {
        if (built[index] == wanted[index])
        {
            ++index;
            continue;
        }
        const std::uint32_t begin = index;
        for (; index != patch.newSize && built[index] != wanted[index]; ++index)
            streams[StreamCorrections].push_back(static_cast<std::uint8_t>(wanted[index] - built[index]));
        PutNumber(streams[StreamPlaces], begin - last);
        PutNumber(streams[StreamPlaces], index - begin);
        last = index;
    }
    if (patch.writesRelocations)
    {
        std::vector<std::uint32_t> toggled;
        std::ranges::set_symmetric_difference(PredictRelocations(oldImage, patch.after, patch.runs, oldRelocated),
            newRelocated, std::back_inserter(toggled));
        std::uint32_t at = 0;
        for (const std::uint32_t address : toggled)
        {
            PutNumber(streams[StreamRelocations], address - at);
            at = address;
        }
    }

    std::vector<std::uint8_t> proof;
    if (!Apply(before, streams, proof, error))
        return false;
    if (!std::ranges::equal(proof, after))
    {
        error = "the patch does not build the new file";
        return false;
    }
    return true;
}

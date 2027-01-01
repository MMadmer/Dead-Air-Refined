// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A chunk is its version, the names it speaks of and its tables. Every struct has one list of its fields; what writes,
// what reads and what finds the rows of today go through the same list, so none of them can forget a field alone. A
// field called `spare` holds nothing and is left out; so are the lists that follow from the rows: seats, companies of a
// vertex, finders.

#include "stdafx.h"
#include "Record.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <limits>
#include <utility>

namespace life::record
{
namespace
{
constexpr size_t most_bytes = 16u << 20;  // of a chunk
constexpr size_t most_record = 8u << 10;  // of a row that sleeps
constexpr u32 no_row = ~0u;

template <typename T>
constexpr T none_of = std::numeric_limits<T>::max();

template <typename Row>
bool same(const Row& a, const Row& b)
{
    static_assert(std::has_unique_object_representations_v<Row>);
    return !std::memcmp(&a, &b, sizeof(Row));
}

// ---- names ----------------------------------------------------------------------------------------------------------

enum class Of : u8
{
    Community,
    Family,
    Squad,
    Calling,
    Activity,
    Outing,
    Dream,
    Origin,
    Hazard,
    Good,
    Region,
    Level,
    Place,
    Story,
    Text,
    Seat,   // of a place
    Vertex, // of a level
    Count
};
constexpr u32 kinds = u32(Of::Count), with_names = u32(Of::Seat);

constexpr Of owner_of(const Of kind)
{
    return kind == Of::Seat ? Of::Place : kind == Of::Vertex ? Of::Level : Of::Count;
}

// What a row is found by in other data.
struct Key
{
    xr_string name;
    Index owner = none;           // of a seat and a vertex, which have no name: a row of the table of owner_of
    u32 number = 0;               // among those of one name; seats of one kind at a place; vertices of a level
    u8 kind = 0;                  // of a seat
    u32 crc = 0;                  // of its way
    Vertex at;                    // of a vertex: where it lies
};

struct Names
{
    virtual ~Names() = default;
    [[nodiscard]] virtual u32 count(Of kind) const = 0;
    [[nodiscard]] virtual Key key(Of kind, u32 row) const = 0;
};

// The rows of the rules and the map that are there now.
class Present final : public Names
{
    using Named = xr_vector<std::pair<const xr_string*, u32>>;
    struct Rows
    {
        Named sorted; // a name and its row, by the name, then by the row
        Named all;    // of each row its name and its number among those of that name
    };

    const Map& m_map;
    Rows m_rows[with_names];
    xr_vector<u32> m_numbers;              // of a vertex in its level
    xr_vector<xr_vector<Index>> m_levels;  // the vertices of each

    template <typename Table>
    void enter(const Of kind, const Table& table)
    {
        auto& [sorted, all] = m_rows[u32(kind)];
        sorted.reserve(table.size());
        for (const auto& row : table)
        {
            const u32 at = u32(sorted.size());
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(row)>, xr_string>)
                sorted.emplace_back(&row, at);
            else
                sorted.emplace_back(&row.name, at);
        }
        all = sorted;
        std::ranges::sort(sorted, [](const auto& a, const auto& b) {
            const int order = a.first->compare(*b.first);
            return order ? order < 0 : a.second < b.second;
        });
        u32 first = 0;
        for (u32 i = 0; i < sorted.size(); ++i)
        {
            if (*sorted[i].first != *sorted[first].first)
                first = i;
            all[sorted[i].second].second = i - first;
        }
    }

    // The same bed as long as the place has it in the same order; else one of the same way.
    [[nodiscard]] u32 seat_of(const Key& told, const u32 place) const
    {
        const std::span<const Seat> seats = m_map.seats_at(Index(place));
        u32 number = 0, other = no_row;
        for (u32 i = 0; i < seats.size(); ++i)
        {
            if (u32(seats[i].kind) != told.kind)
                continue;
            const bool its_way = seats[i].name == told.crc;
            if (number++ == told.number && its_way)
                return m_map.places[place].first_seat + i;
            if (its_way && other == no_row)
                other = m_map.places[place].first_seat + i;
        }
        return other;
    }

    // The nearest of the level, which is the very same one where nobody has touched the graph.
    [[nodiscard]] u32 vertex_of(const Key& told, const u32 level) const
    {
        const auto away = [&](const Index i) { return squared_metres(m_map.vertices[i], told.at); };
        const xr_vector<Index>& all = m_levels[level];
        if (told.number < all.size() && away(all[told.number]) < 1)
            return all[told.number];
        u32 best = no_row;
        for (const Index i : all)
            if (best == no_row || away(i) < away(Index(best)))
                best = i;
        return best;
    }

public:
    Present(const Rules& r, const Map& m) : m_map(m)
    {
        enter(Of::Community, r.communities), enter(Of::Family, r.families), enter(Of::Squad, r.squads);
        enter(Of::Calling, r.callings), enter(Of::Activity, r.activities), enter(Of::Outing, r.outings);
        enter(Of::Dream, r.dreams), enter(Of::Origin, r.origins), enter(Of::Hazard, r.hazards);
        enter(Of::Good, r.goods), enter(Of::Region, m.regions), enter(Of::Level, m.levels);
        enter(Of::Place, m.places), enter(Of::Story, r.stories), enter(Of::Text, r.texts);
        m_levels.resize(m.levels.size());
        m_numbers.resize(m.vertices.size());
        for (size_t i = 0; i < m.vertices.size(); ++i)
            if (m.vertices[i].level < m_levels.size())
            {
                xr_vector<Index>& level = m_levels[m.vertices[i].level];
                m_numbers[i] = u32(level.size());
                level.push_back(Index(i));
            }
    }

    [[nodiscard]] u32 count(const Of kind) const override
    {
        return kind == Of::Seat ? u32(m_map.seats.size()) :
            kind == Of::Vertex ? u32(m_map.vertices.size()) : u32(m_rows[u32(kind)].all.size());
    }

    [[nodiscard]] Key key(const Of kind, const u32 row) const override
    {
        Key told;
        if (kind == Of::Seat)
        {
            const Seat& seat = m_map.seats[row];
            told.owner = seat.place;
            told.kind = u8(seat.kind);
            told.crc = seat.name;
            if (seat.place < m_map.places.size())
                for (u32 i = m_map.places[seat.place].first_seat; i < row; ++i)
                    told.number += m_map.seats[i].kind == seat.kind ? 1 : 0;
        }
        else if (kind == Of::Vertex)
        {
            const Vertex& vertex = m_map.vertices[row];
            told.owner = vertex.level;
            told.number = m_numbers[row];
            told.at = vertex;
        }
        else
        {
            const auto& [name, number] = m_rows[u32(kind)].all[row];
            told.name = *name;
            told.number = number;
        }
        return told;
    }

    // `owner`: the row of today of who it belongs to.
    [[nodiscard]] u32 find(const Of kind, const Key& told, const u32 owner) const
    {
        if (owner_of(kind) != Of::Count)
            return owner >= count(owner_of(kind)) ? no_row :
                kind == Of::Seat ? seat_of(told, owner) : vertex_of(told, owner);
        const Named& sorted = m_rows[u32(kind)].sorted;
        const auto it = std::lower_bound(sorted.begin(), sorted.end(), told.name,
            [](const auto& row, const xr_string& name) { return row.first->compare(name) < 0; });
        const size_t at = size_t(it - sorted.begin()) + told.number;
        return at < sorted.size() && *sorted[at].first == told.name ? sorted[at].second : no_row;
    }
};

// The names a chunk brought, and the rows of today they are.
struct Saved final : Names
{
    xr_vector<Key> keys[kinds];
    xr_vector<u32> now[kinds];

    [[nodiscard]] u32 count(const Of kind) const override { return u32(keys[u32(kind)].size()); }
    [[nodiscard]] Key key(const Of kind, const u32 row) const override { return keys[u32(kind)][row]; }

    void find(const Present& present)
    {
        for (u32 i = 0; i < kinds; ++i)
        {
            const Of above = owner_of(Of(i));
            now[i].reserve(keys[i].size());
            for (const Key& one : keys[i])
            {
                const u32 owner = above == Of::Count || one.owner == none ? no_row : now[u32(above)][one.owner];
                now[i].push_back(present.find(Of(i), one, owner));
            }
        }
    }
};

// Those of a kind lie before those that belong to them.
template <class A>
void tell_names(A& a, xr_vector<Key> (&tables)[kinds])
{
    for (u32 i = 0; i < kinds; ++i)
    {
        const Of above = owner_of(Of(i));
        u32 count = u32(tables[i].size());
        a.number(count);
        if constexpr (A::reads)
        {
            if (count >= none || count > a.left())
                return a.refuse();
            tables[i].resize(count);
        }
        for (Key& key : tables[i])
        {
            a.number(key.number);
            if (above == Of::Count)
            {
                a.string(key.name);
                continue;
            }
            a.number(key.owner);
            if (Of(i) == Of::Seat)
                a.numbers(key.kind, key.crc);
            else
                a.numbers(key.at.x, key.at.y, key.at.z);
            if constexpr (A::reads)
                if (key.owner != none && key.owner >= tables[u32(above)].size())
                    return a.refuse();
        }
    }
}

// ---- the three that go through the fields ---------------------------------------------------------------------------

enum class Table : u8 // of the state, whose rows refer to each other by index
{
    People,
    Companies,
    Vacancies,
    Stores,
    Count
};
using Counts = u32[u32(Table::Count)];

// Writes. A row of data becomes a row of the chunk's own names; without `names` it is written as it is.
class Out
{
    const Names* m_names;
    const xr_vector<char>* m_pool; // given: names of people are written out
    xr_vector<u8> m_bytes;
    xr_vector<Key> m_keys[kinds];
    xr_vector<Index> m_ids[kinds];

    Index id(const Of kind, const u32 at)
    {
        const u32 count = m_names->count(kind);
        if (at >= count)
            return none;
        xr_vector<Index>& ids = m_ids[u32(kind)];
        if (ids.empty())
            ids.assign(count, none);
        if (ids[at] == none)
        {
            Key key = m_names->key(kind, at);
            if (key.owner != none)
                key.owner = id(owner_of(kind), key.owner);
            ids[at] = Index(m_keys[u32(kind)].size());
            m_keys[u32(kind)].push_back(std::move(key));
        }
        return ids[at];
    }

public:
    static constexpr bool reads = false;

    explicit Out(const Names* names = nullptr, const xr_vector<char>* pool = nullptr) : m_names(names), m_pool(pool) {}

    template <typename T>
    void number(const T& value)
    {
        if constexpr (std::is_array_v<T>)
            for (const auto& one : value)
                number(one);
        else if constexpr (std::is_enum_v<T>)
            number(std::underlying_type_t<T>(value));
        else if constexpr (std::is_same_v<T, bool>)
            number(u8(value));
        else
        {
            static_assert(std::is_arithmetic_v<T>);
            const u8* const at = reinterpret_cast<const u8*>(&value);
            m_bytes.insert(m_bytes.end(), at, at + sizeof(value));
        }
    }
    template <typename... T>
    void numbers(const T&... values)
    {
        (number(values), ...);
    }
    template <typename T>
    void choice(const T& value, T)
    {
        number(value);
    }
    template <typename T>
    void below(const T& value, u32)
    {
        number(value);
    }
    template <typename T>
    void row(Table, const T& value)
    {
        number(value);
    }
    template <typename T>
    void may(const Of kind, const T& value)
    {
        if (!m_names)
            number(value == none_of<T> ? no_row : u32(value));
        else
            number(value == none_of<T> ? none : id(kind, value));
    }
    template <typename T>
    void must(const Of kind, const T& value)
    {
        may(kind, value);
    }
    void string(const xr_string& value)
    {
        number(u32(value.size()));
        m_bytes.insert(m_bytes.end(), value.begin(), value.end());
    }
    void text(const u32 at)
    {
        if (m_pool)
            string(at < m_pool->size() ? m_pool->data() + at : "");
        else
            number(at);
    }
    void list(const xr_vector<u16>& all)
    {
        number(u32(all.size()));
        for (const u16 one : all)
            number(one);
    }
    // What birth lines admit: communities, then families; only those that are admitted.
    void columns(const xr_vector<u8>& all)
    {
        if (!m_names)
        {
            number(u32(all.size()));
            return plain(all);
        }
        const u32 communities = m_names->count(Of::Community);
        number(u32(std::ranges::count_if(all, [](const u8 admits) { return admits != 0; })));
        for (u32 i = 0; i < all.size(); ++i)
            if (all[i])
            {
                const bool family = i >= communities;
                numbers(family, family ? id(Of::Family, i - communities) : id(Of::Community, i), all[i]);
            }
    }
    void plain(const xr_vector<u8>& all) { m_bytes.insert(m_bytes.end(), all.begin(), all.end()); }

    xr_vector<u8> take() { return std::exchange(m_bytes, {}); }
    // The version, the names, and all that was written so far.
    void seal(xr_vector<u8>& bytes)
    {
        const xr_vector<u8> body = take();
        number(version);
        tell_names(*this, m_keys);
        plain(body);
        bytes = take();
    }
};

// Reads. Rows of data come out as rows of the chunk's names; Fit makes them those of today.
class In
{
    const u8* m_at;
    const u8* m_end;
    xr_vector<char>* m_pool; // given: names of people are written out and go in here
    u32 m_version = version;
    bool m_raw;              // without names
    bool m_good = true;

public:
    static constexpr bool reads = true;

    explicit In(const std::span<const u8> bytes, xr_vector<char>* pool = nullptr, const bool raw = false)
        : m_at(bytes.data()), m_end(bytes.data() + bytes.size()), m_pool(pool), m_raw(raw)
    {
    }

    // False when it is none this build reads.
    bool dated(u32& is)
    {
        number(is);
        m_version = is;
        return m_good && is && is <= version;
    }
    [[nodiscard]] bool is_first() const { return m_version == 1; }
    [[nodiscard]] bool good() const { return m_good; }
    [[nodiscard]] size_t left() const { return size_t(m_end - m_at); }
    void refuse()
    {
        m_good = false;
        m_at = m_end;
    }

    template <typename T>
    void number(T& value)
    {
        if constexpr (std::is_array_v<T>)
            for (auto& one : value)
                number(one);
        else if constexpr (std::is_enum_v<T>)
        {
            std::underlying_type_t<T> told{};
            number(told);
            value = T(told);
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
            u8 told = 0;
            number(told);
            value = told != 0;
        }
        else
        {
            static_assert(std::is_arithmetic_v<T>);
            value = T{};
            if (left() < sizeof(value))
                return refuse();
            std::memcpy(&value, m_at, sizeof(value));
            m_at += sizeof(value);
        }
    }
    template <typename... T>
    void numbers(T&... values)
    {
        (number(values), ...);
    }
    template <typename T>
    void choice(T& value, const T last)
    {
        number(value);
        if (value > last)
        {
            value = T{};
            refuse();
        }
    }
    template <typename T>
    void below(T& value, const u32 count)
    {
        number(value);
        if (value >= count)
        {
            value = T{};
            refuse();
        }
    }
    template <typename T>
    void row(Table, T& value)
    {
        number(value);
    }
    template <typename T>
    void may(Of, T& value)
    {
        u32 told = no_row;
        if (m_raw)
            number(told);
        else
        {
            Index id = none;
            number(id);
            told = id == none ? no_row : id;
        }
        if (told != no_row && told >= none_of<T>)
        {
            told = no_row;
            refuse();
        }
        value = told == no_row ? none_of<T> : T(told);
    }
    template <typename T>
    void must(const Of kind, T& value)
    {
        may(kind, value);
    }
    void string(xr_string& value)
    {
        u32 size = 0;
        number(size);
        if (size > left())
            return refuse();
        value.assign(reinterpret_cast<const char*>(m_at), size);
        m_at += size;
    }
    void text(u32& at)
    {
        if (!m_pool)
            return number(at);
        xr_string value;
        string(value);
        if (m_pool->empty())
            m_pool->push_back(0);
        at = 0;
        if (value.empty())
            return;
        at = u32(m_pool->size());
        m_pool->insert(m_pool->end(), value.begin(), value.end());
        m_pool->push_back(0);
    }
    void list(xr_vector<u16>& all)
    {
        u32 count = 0;
        number(count);
        if (count > left() / sizeof(u16))
            return refuse();
        all.resize(count);
        for (u16& one : all)
            number(one);
    }
    // With names the three bytes of each stay as they are until Fit.
    void columns(xr_vector<u8>& all)
    {
        u32 count = 0;
        number(count);
        if (count > left())
            return refuse();
        for (u32 i = 0; i < count && m_good; ++i)
        {
            if (m_raw)
            {
                number(all.emplace_back());
                continue;
            }
            bool family = false;
            u8 id = none8, value = 0;
            number(family);
            may(family ? Of::Family : Of::Community, id);
            number(value);
            all.insert(all.end(), {u8(family), id, value});
        }
    }
};

// Turns the rows of a chunk's names into those of today and holds every index against its table.
class Fit
{
    const Saved& m_book;
    const Present& m_present;
    const Counts& m_counts;
    size_t m_pool; // how long the pool of names is
    bool m_good = true, m_less = false, m_lost = false;

    // False when nobody brings it.
    template <typename T>
    bool find(const Of kind, T& value)
    {
        if (value == none_of<T>)
            return true;
        if (value >= m_book.count(kind))
        {
            m_good = false;
            value = none_of<T>;
            return true;
        }
        const u32 now = m_book.now[u32(kind)][value];
        value = now >= none_of<T> ? none_of<T> : T(now);
        m_less = m_less || value == none_of<T>;
        return value != none_of<T>;
    }

public:
    static constexpr bool reads = false;

    Fit(const Saved& book, const Present& present, const Counts& counts, const size_t pool)
        : m_book(book), m_present(present), m_counts(counts), m_pool(pool)
    {
    }

    [[nodiscard]] bool good() const { return m_good; }
    [[nodiscard]] bool less() const { return m_less; } // a name nobody brings
    [[nodiscard]] bool lost() const { return m_lost; } // one it cannot be without

    template <typename T>
    void number(const T&)
    {
    }
    template <typename... T>
    void numbers(const T&...)
    {
    }
    template <typename T>
    void choice(const T&, T)
    {
    }
    template <typename T>
    void below(const T&, u32)
    {
    }
    template <typename T>
    void row(const Table table, const T& value)
    {
        m_good = m_good && (value == none_of<T> || value < m_counts[u32(table)]);
    }
    template <typename T>
    void may(const Of kind, T& value)
    {
        find(kind, value);
    }
    template <typename T>
    void must(const Of kind, T& value)
    {
        m_lost = !find(kind, value) || m_lost;
    }
    void string(const xr_string&) {}
    void list(const xr_vector<u16>&) {}
    void text(const u32 at) { m_good = m_good && (!at || at < m_pool); }
    void columns(xr_vector<u8>& all)
    {
        const xr_vector<u8> told = std::exchange(all, {});
        const size_t communities = m_present.count(Of::Community);
        all.resize(communities + m_present.count(Of::Family));
        for (size_t i = 0; i + 2 < told.size(); i += 3)
        {
            u8 column = told[i + 1];
            find(told[i] ? Of::Family : Of::Community, column);
            if (column != none8)
                all[told[i] ? communities + column : column] = told[i + 2];
        }
    }
};

// ---- the fields -----------------------------------------------------------------------------------------------------

// What a number that may name anything is, when its row says so.
enum class About : u8
{
    Number, // a key, a serial, money
    Community,
    Family,
    Good,
    Hazard,
    Region,
    Place
};

template <class A>
void about(A& a, const About is, u32& value, const bool needed = false)
{
    const auto name = [&](const Of kind, auto row) {
        row = value < none_of<decltype(row)> ? decltype(row)(value) : none_of<decltype(row)>;
        if (needed)
            a.must(kind, row);
        else
            a.may(kind, row);
        value = row;
    };
    switch (is)
    {
    case About::Number: a.number(value); break;
    case About::Community: name(Of::Community, none8); break;
    case About::Family: name(Of::Family, none8); break;
    case About::Good: name(Of::Good, none8); break;
    case About::Hazard: name(Of::Hazard, none8); break;
    case About::Region: name(Of::Region, none); break;
    case About::Place: name(Of::Place, none); break;
    }
}

About about_of(const Entry& e)
{
    if (e.flags & EntryFlags::Beasts)
        return About::Family;
    if (e.flags & EntryFlags::Community)
        return About::Community;
    if (e.flags & EntryFlags::Company)
        return About::Number;
    switch (e.kind)
    {
    case EntryKind::Emission:
    case EntryKind::Storm: return About::Hazard;
    case EntryKind::Delivered:
    case EntryKind::CaravanLost:
    case EntryKind::Ordered:
    case EntryKind::Robbed: return About::Good;
    default: return About::Number;
    }
}

About about_of(const u8 flags) // EntryFlags
{
    return flags & EntryFlags::Good ? About::Good :
        flags & EntryFlags::Beasts ? About::Family :
        flags & EntryFlags::Community ? About::Community : About::Number;
}

About about_of(const OfferKind kind)
{
    return kind == OfferKind::Goods ? About::Good : kind == OfferKind::Nest ? About::Family : About::Number;
}

// Rows that lie in the state by their place alone say here whose they are.
struct RegionRow
{
    Index region = none;
    RegionState state;
};
struct RelationRow
{
    u8 a = none8, b = none8;
    Relation state;
};
struct PopulationRow
{
    u8 community = none8;
    Population state;
    Campaign war;
};
struct AccountRow
{
    Index region = none;
    u8 family = none8;
    Account state;
};
struct PlaceRow
{
    Index place = none;
    PlaceState state;
};
struct HazardRow
{
    u8 hazard = none8;
    HazardState state;
};
struct StoryRow
{
    Index story = none;
    Time at = 0;
    xr_vector<u32> used; // State::words_used of its remarks
};
struct StoreRow
{
    struct Shelf
    {
        u8 good = none8;
        bool ordered = false;
        s32 days = 0, index = whole;
    };
    Index place = none;
    Time at = 0;
    Shelf shelves[Limits::goods];
};
struct CompanyRow
{
    bool free = false; // nobody's: its generation alone
    Company company;
    Route route;
    Known known;
    u8 good = none8;   // the top byte of Company::loads
    u8 points = 0;     // of the route, those it has done with counted
    About purpose = About::Number;
};
struct PersonRow
{
    bool free = false;
    Person person;
    Past past;
    About dream = About::Number;
};

// What goes to sleep when nobody brings a name it cannot be without. The order is the format's: a new one goes last.
using Sleeper = std::variant<RegionRow, RelationRow, PopulationRow, AccountRow, PlaceRow, HazardRow, StoryRow, StoreRow,
    CompanyRow, PersonRow>;
struct Slept
{
    xr_vector<u8> bytes; // a small chunk of its own: Out::seal
};

// Whoever adds a field to a row of the state meets its line here: it belongs into `fields`, too.
static_assert(sizeof(Past) == 180 && sizeof(Known) == 32 && sizeof(Departed) == 12 && sizeof(PlaceState) == 96);
static_assert(sizeof(RegionState) == 12 && sizeof(Account) == 24 && sizeof(Population) == 12 && sizeof(Campaign) == 24);
static_assert(sizeof(Relation) == 24 && sizeof(Truce) == 12 && sizeof(Fight) == 32 && sizeof(Store) == 56);
static_assert(sizeof(HazardState) == 28 && sizeof(Vacancy) == 24 && sizeof(Birth) == 16 && sizeof(Pursuit) == 12);
static_assert(sizeof(Offer) == 28 && sizeof(Said) == 56 && sizeof(Talk) == 80 && sizeof(Player) == 10);

template <class A, typename Row>
void rows(A& a, xr_vector<Row>& table, const u32 most = ~0u)
{
    const auto one = [&](Row& row) {
        if constexpr (std::is_arithmetic_v<Row>)
            a.number(row);
        else
            fields(a, row);
    };
    u32 count = u32(table.size());
    a.number(count);
    if constexpr (A::reads)
    {
        // A row takes a byte at the least, and nothing is made before its bytes are there.
        if (count > most || count > a.left())
            return a.refuse();
        for (u32 i = 0; i < count && a.good(); ++i)
            one(table.emplace_back());
    }
    else
        for (Row& row : table)
            one(row);
}

// Whether these are the bytes of a save of the first version.
template <class A>
bool is_first([[maybe_unused]] const A& a)
{
    if constexpr (A::reads)
        return a.is_first();
    else
        return false;
}

// What the game owns and the life changes: the first version said the figure itself.
template <class A, typename T>
void change(A& a, T& value, bool& outright)
{
    a.number(value);
    if (is_first(a))
        outright = true;
    else
        a.number(outright);
}

template <class Any, size_t... I>
bool become(Any& any, const u8 which, std::index_sequence<I...>)
{
    return ((which == I && (static_cast<void>(any.template emplace<I>()), true)) || ...);
}

template <class A, typename... Rows>
void fields(A& a, std::variant<Rows...>& any)
{
    u8 which = u8(any.index());
    a.number(which);
    if constexpr (A::reads)
        if (!become(any, which, std::index_sequence_for<Rows...>{}))
            return a.refuse();
    std::visit([&](auto& row) { fields(a, row); }, any);
}

template <class A>
void fields(A& a, Slept& one)
{
    rows(a, one.bytes, u32(most_record));
}

template <class A>
void fields(A& a, RegionRow& row)
{
    a.must(Of::Region, row.region);
    a.numbers(row.state.mark, row.state.marked, row.state.outposts_start, row.state.bases_start);
}

template <class A>
void fields(A& a, RelationRow& row)
{
    a.must(Of::Community, row.a), a.must(Of::Community, row.b);
    Relation& state = row.state;
    a.numbers(state.value, state.tension, state.at, state.truce);
    a.numbers(state.drifted, state.lately, state.peak, state.drifted_on);
    if (!is_first(a))
        a.number(state.untold);
}

template <class A>
void fields(A& a, PopulationRow& row)
{
    a.must(Of::Community, row.community);
    a.numbers(row.state.start, row.state.alive, row.state.due, row.state.last_party);
    Campaign& war = row.war;
    a.may(Of::Community, war.attacker), a.may(Of::Community, war.defender);
    a.choice(war.stage, WarStage::Rest);
    a.may(Of::Place, war.stake), a.may(Of::Place, war.base);
    a.numbers(war.tries, war.morale, war.began, war.next, war.sent, war.alive);
}

template <class A>
void fields(A& a, AccountRow& row)
{
    a.must(Of::Region, row.region), a.must(Of::Family, row.family);
    Account& state = row.state;
    a.numbers(state.due, state.alive, state.start, state.quota, state.settled, state.quota_start, state.born);
}

template <class A>
void fields(A& a, PlaceRow& row)
{
    a.must(Of::Place, row.place);
    PlaceState& state = row.state;
    a.may(Of::Community, state.owner), a.may(Of::Community, state.first_owner);
    a.numbers(state.stay, state.coming, state.garrison, state.flags, state.stock, state.fear, state.trouble);
    a.numbers(state.beasts, state.feared, state.changed, state.cleared, state.asked, state.board, state.visits);
}

template <class A>
void fields(A& a, HazardRow& row)
{
    a.must(Of::Hazard, row.hazard);
    HazardState& state = row.state;
    a.choice(state.phase, HazardPhase::Over);
    a.numbers(state.turned, state.dead, state.hour, state.last, state.levels_done, state.next, state.until);
    a.may(Of::Level, state.level);
    a.number(state.followed);
}

template <class A>
void fields(A& a, StoryRow& row)
{
    a.must(Of::Story, row.story);
    a.number(row.at);
    rows(a, row.used);
}

template <class A>
void fields(A& a, StoreRow& row)
{
    a.must(Of::Place, row.place);
    a.number(row.at);
    for (StoreRow::Shelf& shelf : row.shelves)
    {
        a.may(Of::Good, shelf.good);
        a.numbers(shelf.ordered, shelf.days, shelf.index);
    }
}

template <class A>
void fields(A& a, CompanyRow& row)
{
    Company& c = row.company;
    a.numbers(row.free, c.generation);
    if (row.free)
        return;
    a.numbers(c.key, c.object, c.crc, c.flags, c.count);
    a.must(Of::Community, c.community), a.must(Of::Family, c.family), a.may(Of::Squad, c.kind);
    a.row(Table::People, c.first), a.row(Table::Companies, c.with);
    a.may(Of::Place, c.home), a.may(Of::Place, c.place), a.may(Of::Place, c.goal), a.may(Of::Place, c.came_from);
    a.may(Of::Vertex, c.vertex), a.may(Of::Vertex, c.to);
    a.may(Of::Outing, c.outing), a.may(Of::Hazard, c.hazard);
    a.choice(c.urgency, Urgency::Wish), a.choice(c.way, Way::Gone);
    for (Reason& reason : c.reasons)
        a.choice(reason, Reason::Habit);
    a.numbers(c.left, c.until, c.stage, c.strength, c.hungry, c.afraid, c.draws, c.health, c.missed);
    a.below(c.step, Limits::steps);
    a.choice(row.purpose, About::Place);
    about(a, row.purpose, c.purpose);
    a.may(Of::Good, row.good), a.number(c.loads);
    a.number(row.known.entries);

    Route& route = row.route;
    a.below(row.points, Route::most + 1), a.below(route.count, row.points + 1u), a.below(route.at, route.count + 1u);
    for (u32 i = 0; i < row.points; ++i)
        a.may(Of::Vertex, route.points[i]);
}

template <class A>
void fields(A& a, PersonRow& row)
{
    Person& p = row.person;
    a.numbers(row.free, p.generation);
    if (row.free)
        return;
    a.numbers(p.serial, p.object, p.marks, p.rank, p.health, p.met, p.traits, p.shift);
    a.row(Table::Companies, p.company), a.row(Table::People, p.next);
    a.may(Of::Place, p.home), a.may(Of::Seat, p.seat);
    a.must(Of::Community, p.community), a.may(Of::Calling, p.calling), a.may(Of::Activity, p.activity);
    a.choice(p.freedom, Freedom::Fixed), a.below(p.step, Limits::steps);
    a.numbers(p.from, p.until, p.well, p.purse, p.draws);

    Past& past = row.past;
    for (Tie& tie : past.ties)
    {
        a.numbers(tie.who, tie.value, tie.day);
        a.choice(tie.kind, TieKind::Leader);
    }
    for (Memory& memory : past.memories)
    {
        a.numbers(memory.entry, memory.weight, memory.day);
        a.below(memory.part, u32(Part::Told) + 1);
    }
    a.text(past.name), a.text(past.profile), a.text(past.successor);
    a.numbers(past.section_crc, past.name_crc, past.entered);
    a.may(Of::Place, past.came_by), a.may(Of::Place, past.left_home);
    a.may(Of::Origin, past.origin), a.may(Of::Dream, past.dream);
    a.choice(row.dream, About::Place);
    about(a, row.dream, past.dream_object);
    a.numbers(past.of_outings, past.climbed, past.people, past.beasts, past.artefacts, past.outings, past.wounds);
    a.numbers(past.saved, past.places, past.dream_day, past.climbed_at, past.loads, past.evidence, past.homeward);
}

template <class A>
void fields(A& a, Departed& row)
{
    a.numbers(row.serial, row.entry);
    a.text(row.name);
}

template <class A>
void fields(A& a, Absent& row)
{
    a.numbers(row.company, row.who, row.missed);
    a.must(Of::Place, row.home), a.may(Of::Place, row.place);
}

template <class A>
void fields(A& a, Truce& row)
{
    a.numbers(row.a, row.b, row.until);
}

template <class A>
void fields(A& a, Fight& row)
{
    a.number(row.key);
    for (auto& side : row.sides)
        for (Index& company : side)
            a.row(Table::Companies, company);
    a.may(Of::Place, row.place), a.may(Of::Vertex, row.vertex);
    a.below(row.home, 3), a.below(row.cause, u32(Cause::Player) + 1);
    a.numbers(row.began_with, row.rounds, row.heard, row.next);
}

template <class A>
void fields(A& a, Vacancy& row)
{
    a.must(Of::Place, row.place), a.must(Of::Calling, row.calling), a.must(Of::Community, row.community);
    a.text(row.section);
    a.numbers(row.was, row.comes, row.since, row.company);
}

template <class A>
void fields(A& a, Birth& row)
{
    a.must(Of::Place, row.place), a.must(Of::Place, row.from);
    a.must(Of::Community, row.community), a.must(Of::Family, row.family);
    a.row(Table::Vacancies, row.vacancy);
    a.numbers(row.intent, row.since);
}

template <class A>
void fields(A& a, Pursuit& row)
{
    a.numbers(row.company, row.whom, row.until);
}

template <class A>
void fields(A& a, Offer& row)
{
    a.choice(row.kind, OfferKind::Captive);
    a.must(Of::Good, row.good), a.must(Of::Place, row.place);
    about(a, about_of(row.kind), row.about, true);
    a.numbers(row.key, row.taken, row.over, row.giver, row.amount, row.pay, row.until);
}

template <class A>
void fields(A& a, Talk& talk)
{
    a.may(Of::Story, talk.row), a.may(Of::Place, talk.place), a.may(Of::Vertex, talk.vertex);
    a.choice(talk.call, CallKind::Visit), a.choice(talk.motive, Motive::Duty);
    a.number(talk.is);
    about(a, about_of(talk.is), talk.about, true);
    a.numbers(talk.key, talk.began, talk.next, talk.until, talk.cast, talk.entry, talk.amount, talk.marks);
    a.numbers(talk.helper, talk.need, talk.flags, talk.step);
}

template <class A>
void fields(A& a, Said& row)
{
    a.number(row.flags);
    about(a, about_of(row.flags), row.about, true);
    a.must(Of::Text, row.text), a.must(Of::Community, row.channel);
    a.may(Of::Place, row.place), a.may(Of::Vertex, row.vertex);
    a.numbers(row.number, row.time, row.who, row.to, row.talk, row.amount, row.cast, row.loud, row.direct);
}

template <class A>
void fields(A& a, Entry& row)
{
    a.number(row.flags);
    a.choice(row.kind, EntryKind::Studied), a.choice(row.cause, Cause::Player);
    about(a, about_of(row), row.about);
    a.may(Of::Place, row.place), a.may(Of::Vertex, row.vertex);
    a.numbers(row.number, row.time, row.weight, row.who, row.whom, row.amount);
}
static_assert(u32(EntryKind::Studied) + 1 == u32(EntryKind::Count) && u32(CallKind::Visit) + 1 == u32(CallKind::Count));

template <class A>
void fields(A& a, Event& row)
{
    a.choice(row.kind, EventKind::Talk);
    a.numbers(row.time, row.generation);
    switch (row.kind)
    {
    case EventKind::Leg:
    case EventKind::Stay: a.row(Table::Companies, row.who); break;
    case EventKind::Occupation: a.row(Table::People, row.who); break;
    case EventKind::Succession: a.row(Table::Vacancies, row.who); break;
    case EventKind::Stock: a.row(Table::Stores, row.who); break;
    case EventKind::Council:
    case EventKind::Campaign:
    case EventKind::Arrivals: a.must(Of::Community, row.who); break;
    case EventKind::Region: a.must(Of::Region, row.who); break;
    case EventKind::Hazard:
    case EventKind::HazardAt: a.must(Of::Hazard, row.who); break;
    default: a.number(row.who); break;
    }
    if (row.kind == EventKind::HazardAt)
        a.must(Of::Level, row.extra);
    else
        a.number(row.extra);
}

template <class A>
void fields(A& a, Player& row)
{
    a.may(Of::Vertex, row.vertex), a.may(Of::Place, row.place), a.may(Of::Level, row.level);
    a.may(Of::Community, row.community);
    a.below(row.step, Limits::steps), a.number(row.asleep);
}

// ---- facts and intents: without a row that is their whole matter they are let go ------------------------------------

template <class A>
void fields(A& a, fact::PersonHere& f)
{
    a.must(Of::Community, f.community), a.may(Of::Calling, f.calling), a.may(Of::Place, f.home);
    a.numbers(f.object, f.squad, f.section, f.rank, f.health, f.online, f.evidence, f.purse, f.reputation, f.panic);
    a.numbers(f.said_traits, f.traits);
    a.string(f.name), a.string(f.profile), a.string(f.succession);
}

template <class A>
void fields(A& a, fact::SquadHere& f)
{
    a.must(Of::Community, f.community), a.must(Of::Family, f.family), a.may(Of::Squad, f.kind);
    a.may(Of::Vertex, f.vertex), a.may(Of::Place, f.place), a.may(Of::Place, f.goal), a.may(Of::Place, f.home);
    a.numbers(f.object, f.section, f.count, f.strength, f.flags, f.answers);
}

template <class A>
void fields(A& a, fact::Gone& f)
{
    a.number(f.object);
}

template <class A>
void fields(A& a, fact::Died& f)
{
    a.choice(f.cause, Cause::Player);
    a.may(Of::Vertex, f.vertex), a.may(Of::Place, f.place);
    a.numbers(f.object, f.squad, f.killer, f.killers, f.seen);
}

template <class A>
void fields(A& a, fact::Fell& f)
{
    fields(a, f.death);
    a.list(f.deed), a.list(f.fall);
}

template <class A>
void fields(A& a, fact::Pack& f)
{
    a.numbers(f.squad, f.count);
}

template <class A>
void fields(A& a, fact::Held& f)
{
    a.may(Of::Place, f.goal);
    a.numbers(f.squad, f.held, f.foreign);
}

template <class A>
void fields(A& a, fact::At& f)
{
    a.must(Of::Vertex, f.vertex);
    a.numbers(f.squad, f.online);
}

template <class A>
void fields(A& a, fact::Arrived& f)
{
    a.must(Of::Place, f.place), a.number(f.squad);
}

template <class A>
void fields(A& a, fact::Cannot& f)
{
    a.must(Of::Place, f.place), a.number(f.squad);
}

template <class A>
void fields(A& a, fact::Chose& f)
{
    a.must(Of::Place, f.place), a.number(f.squad);
}

template <class A>
void fields(A& a, fact::Body& f)
{
    a.numbers(f.object, f.health);
    if (is_first(a))
    {
        u16 rank = 0;
        u32 purse = 0;
        a.numbers(rank, purse);
    }
}

template <class A>
void fields(A& a, fact::Gained& f)
{
    a.numbers(f.object, f.money, f.rank);
}

template <class A>
void fields(A& a, fact::Carries& f)
{
    a.numbers(f.object, f.loads);
}

template <class A>
void fields(A& a, fact::Seated& f)
{
    a.may(Of::Seat, f.seat), a.may(Of::Activity, f.activity), a.number(f.object);
}

template <class A>
void fields(A& a, fact::Member& f)
{
    a.numbers(f.object, f.squad);
}

template <class A>
void fields(A& a, fact::Community& f)
{
    a.must(Of::Community, f.community), a.number(f.object);
}

template <class A>
void fields(A& a, fact::Keep& f)
{
    a.choice(f.freedom, Freedom::Fixed);
    a.numbers(f.object, f.set, f.duty);
}

template <class A>
void fields(A& a, fact::Lines& f)
{
    a.must(Of::Place, f.place), a.number(f.open);
    a.columns(f.admitted);
}

template <class A>
void fields(A& a, fact::Owner& f)
{
    a.must(Of::Place, f.place), a.must(Of::Community, f.community);
}

template <class A>
void fields(A& a, fact::PlaceMark& f)
{
    a.must(Of::Place, f.place), a.numbers(f.flag, f.set);
}

template <class A>
void fields(A& a, fact::Relations& f)
{
    a.must(Of::Community, f.a), a.must(Of::Community, f.b), a.number(f.value);
}

template <class A>
void fields(A& a, fact::Shot& f)
{
    a.numbers(f.squad, f.at);
}

template <class A>
void fields(A& a, fact::Helped& f)
{
    a.numbers(f.object, f.by);
}

template <class A>
void fields(A& a, fact::Found& f)
{
    a.may(Of::Place, f.place), a.numbers(f.object, f.artefacts);
}

template <class A>
void fields(A& a, fact::Traded& f)
{
    a.must(Of::Place, f.place), a.must(Of::Good, f.good), a.number(f.loads);
}

template <class A>
void fields(A& a, fact::Paid& f)
{
    a.numbers(f.object, f.squad, f.money, f.toll);
}

template <class A>
void fields(A& a, fact::PlayerAt& f)
{
    a.may(Of::Vertex, f.vertex), a.may(Of::Place, f.place), a.may(Of::Level, f.level);
    a.may(Of::Community, f.community);
    a.below(f.step, Limits::steps), a.number(f.asleep);
}

template <class A>
void fields(A& a, fact::Emission& f)
{
    a.must(Of::Hazard, f.hazard), a.choice(f.phase, HazardPhase::Over), a.number(f.hour);
}

template <class A>
void fields(A& a, fact::Speed& f)
{
    a.number(f.speed);
}

template <class A>
void fields(A& a, fact::Ceiling& f)
{
    a.number(f.days);
}

template <class A>
void fields(A& a, fact::AddAge& f)
{
    a.number(f.thousandths);
}

template <class A>
void fields(A& a, fact::Options& f)
{
    a.numbers(f.people, f.beasts);
}

template <class A>
void fields(A& a, fact::Offered& f)
{
    a.numbers(f.key, f.taken, f.over, f.done);
}

template <class A>
void fields(A& a, fact::Answer& f)
{
    a.numbers(f.talk, f.met, f.money);
}

template <class A>
void fields(A& a, fact::Happened& f)
{
    a.number(f.is);
    about(a, about_of(f.is), f.about, true);
    a.numbers(f.who, f.whom, f.amount);
    a.string(f.event);
}

template <class A>
void fields(A& a, fact::Told& f)
{
    a.may(Of::Place, f.place);
    a.numbers(f.who, f.weight, f.amount);
    a.string(f.text);
}

template <class A>
void fields(A& a, fact::Order& f)
{
    a.must(Of::Place, f.place); // none releases it: a lost one must not
    a.numbers(f.squad, f.until, f.hold, f.owner);
}

template <class A>
void fields(A& a, fact::Bring& f)
{
    a.must(Of::Community, f.community), a.must(Of::Family, f.family);
    a.may(Of::Place, f.source), a.may(Of::Place, f.home);
    a.text(f.section), a.string(f.squad);
}

template <class A>
void fields(A& a, fact::Void& f)
{
    a.numbers(f.intent, f.serial, f.key);
}

template <class A>
void fields(A& a, fact::Done& f)
{
    a.numbers(f.intent, f.serial, f.object, f.section);
}

template <class A>
void fields(A& a, intent::Go& i)
{
    a.must(Of::Place, i.goal), a.may(Of::Outing, i.outing);
}

template <class A>
void fields(A& a, intent::Stand& i)
{
    a.must(Of::Vertex, i.vertex);
}

template <class A>
void fields(A& a, intent::Arrive& i)
{
    a.must(Of::Place, i.place), a.number(i.until);
}

template <class A>
void fields(A&, intent::Ask&)
{
}

template <class A>
void fields(A&, intent::Leave&)
{
}

template <class A>
void fields(A& a, intent::Merge& i)
{
    a.number(i.into);
}

template <class A>
void fields(A& a, intent::Do& i)
{
    a.may(Of::Seat, i.seat), a.may(Of::Activity, i.activity), a.numbers(i.from, i.until);
}

template <class A>
void fields(A& a, intent::Die& i)
{
    a.choice(i.cause, Cause::Player);
    a.may(Of::Vertex, i.vertex), a.may(Of::Place, i.place);
    a.numbers(i.killer, i.body);
}

template <class A>
void fields(A& a, intent::Hurt& i)
{
    a.number(i.health);
}

template <class A>
void fields(A& a, intent::Move& i)
{
    a.number(i.squad);
}

template <class A>
void fields(A& a, intent::Turn& i)
{
    a.must(Of::Community, i.community);
}

template <class A>
void fields(A& a, intent::Join& i)
{
    a.must(Of::Community, i.community), a.number(i.squad);
}

template <class A>
void fields(A& a, intent::Rise& i)
{
    if (is_first(a))
    {
        u16 rank = 0;
        a.number(rank);
        i.rank = rank;
        i.outright = true;
    }
    else
        a.numbers(i.rank, i.outright);
    a.number(i.kit);
}

template <class A>
void fields(A& a, intent::Purse& i)
{
    change(a, i.money, i.outright);
}

template <class A>
void fields(A& a, intent::Thin& i)
{
    a.choice(i.cause, Cause::Player), a.number(i.count);
}

template <class A>
void fields(A& a, intent::Bear& i)
{
    a.must(Of::Place, i.place), a.must(Of::Place, i.from);
    a.must(Of::Community, i.community), a.must(Of::Family, i.family);
    a.text(i.section), a.number(i.since);
}

template <class A>
void fields(A& a, intent::Own& i)
{
    a.must(Of::Place, i.place), a.must(Of::Community, i.community);
}

template <class A>
void fields(A& a, intent::Supply& i)
{
    a.must(Of::Place, i.place), a.must(Of::Good, i.good), a.number(i.index);
}

template <class A>
void fields(A& a, intent::Stocked& i)
{
    a.must(Of::Place, i.place), a.number(i.artefacts);
}

template <class A>
void fields(A& a, intent::AskLines& i)
{
    a.must(Of::Place, i.place);
}

template <class A>
void fields(A& a, intent::Relate& i)
{
    a.must(Of::Community, i.a), a.must(Of::Community, i.b);
    change(a, i.value, i.outright);
}

template <class A>
void fields(A& a, intent::Perform& i)
{
    a.choice(i.act, intent::Act::Release), a.may(Of::Place, i.place);
    a.numbers(i.other, i.until, i.amount);
}

template <class A>
void fields(A& a, intent::Say& i)
{
    a.number(i.said);
}

template <class A>
void fields(A& a, intent::OfferMade& i)
{
    a.number(i.key);
}

template <class A>
void fields(A& a, intent::OfferOver& i)
{
    a.number(i.key);
}

template <class A>
void fields(A& a, intent::Heard& i)
{
    a.must(Of::Vertex, i.vertex), a.numbers(i.shooters, i.beasts);
}

template <class A>
void fields(A& a, intent::Wave& i)
{
    a.must(Of::Level, i.level), a.number(i.packs);
}

template <class A>
void fields(A&, intent::AgeShown&)
{
}

template <class A>
void fields(A& a, Fact& row)
{
    a.number(row.time);
    fields(a, row.what);
}

template <class A>
void fields(A& a, Intent& row)
{
    a.numbers(row.number, row.time, row.object, row.generation, row.serial, row.key);
    fields(a, row.what);
}

// ---- the chunks -----------------------------------------------------------------------------------------------------

struct ZoneChunk
{
    u64 seed = 0;
    s64 origin = 0;
    Time now = 0;
    u32 generation = 0;
    s32 people_option = whole, beasts_option = whole;
    Clock clock;
    xr_vector<RegionRow> regions;
    xr_vector<RelationRow> relations; // of those that have any
};

template <class A>
void fields(A& a, ZoneChunk& zone)
{
    a.numbers(zone.seed, zone.origin, zone.now, zone.generation, zone.people_option, zone.beasts_option);
    a.numbers(zone.clock.start, zone.clock.T0, zone.clock.D0, zone.clock.speed, zone.clock.ceiling);
    rows(a, zone.regions), rows(a, zone.relations);
}

struct WorldChunk
{
    u32 next_serial = 0, next_company = 0, next_fight = 0, next_entry = 0, next_offer = 0, next_intent = 0;
    Air air;
    Player player;
    xr_vector<PopulationRow> populations;
    xr_vector<AccountRow> accounts;
    xr_vector<PlaceRow> places;
    xr_vector<fact::Lines> lines;
    xr_vector<HazardRow> hazards;
    xr_vector<StoryRow> stories;
    xr_vector<StoreRow> stores;
    xr_vector<CompanyRow> companies;
    xr_vector<PersonRow> people;
    xr_vector<Departed> departed;
    xr_vector<Absent> absent;
    xr_vector<Truce> truces;
    xr_vector<Fight> fights;
    xr_vector<Vacancy> vacancies;
    xr_vector<Birth> births;
    xr_vector<Pursuit> pursuits;
    xr_vector<Offer> offers;
    xr_vector<Talk> talks;
    xr_vector<Said> said;
    xr_vector<Event> events;
    xr_vector<Fact> facts;
    xr_vector<Intent> intents;
    xr_vector<Slept> asleep;
};

template <class A>
void fields(A& a, WorldChunk& w)
{
    a.numbers(w.next_serial, w.next_company, w.next_fight, w.next_entry, w.next_offer, w.next_intent);
    a.numbers(w.air.next_said, w.air.next_talk, w.air.seen, w.air.offers, w.air.story, w.air.matter);
    fields(a, w.player);
    rows(a, w.populations), rows(a, w.accounts), rows(a, w.places), rows(a, w.lines), rows(a, w.hazards);
    rows(a, w.stories), rows(a, w.stores), rows(a, w.companies, Limits::companies), rows(a, w.people, Limits::people);
    rows(a, w.departed), rows(a, w.absent), rows(a, w.truces), rows(a, w.fights), rows(a, w.vacancies, none - 1u);
    rows(a, w.births), rows(a, w.pursuits), rows(a, w.offers), rows(a, w.talks), rows(a, w.said), rows(a, w.events);
    rows(a, w.facts), rows(a, w.intents), rows(a, w.asleep, Limits::sleeping);
}

struct JournalChunk
{
    xr_vector<char> text; // State::text as it is: names of people are offsets of it
    xr_vector<Entry> entries;
};

template <class A>
void fields(A& a, JournalChunk& journal)
{
    rows(a, journal.text), rows(a, journal.entries);
}

// ---- out of the state -----------------------------------------------------------------------------------------------

template <typename Row>
Row at_or_none(const xr_vector<Row>& table, const size_t i)
{
    return i < table.size() ? table[i] : Row{};
}

About purpose_of(const Rules& r, const Company& c)
{
    if (c.outing >= r.outings.size())
        return About::Number;
    switch (r.outings[c.outing].kind)
    {
    case OutingKind::Caravan:
    case OutingKind::Guide:
    case OutingKind::Raid:
    case OutingKind::Relief: return About::Place;
    default: return About::Number;
    }
}

About object_of(const Rules& r, const u8 dream)
{
    if (dream >= r.dreams.size())
        return About::Number;
    const Dream::Aim aim = r.dreams[dream].aim;
    return aim == Dream::Aim::Faction ? About::Community : aim == Dream::Aim::Region ? About::Region : About::Number;
}

CompanyRow company_row(const State& s, const Rules& r, const size_t i)
{
    CompanyRow row;
    row.company = s.companies[i];
    row.route = at_or_none(s.routes, i);
    row.known = at_or_none(s.known, i);

    Company blank;
    blank.way = Way::Gone;
    blank.generation = row.company.generation;
    row.free = same(row.company, blank) && same(row.route, Route{}) && same(row.known, Known{});

    row.good = u8(row.company.loads >> 24);
    row.company.loads &= 0xffffff;
    row.purpose = purpose_of(r, row.company);
    Route& route = row.route;
    route.count = u8(std::min<u32>(route.count, Route::most));
    route.at = std::min(route.at, route.count);
    u32 points = Route::most;
    while (points > route.count && !route.points[points - 1])
        --points;
    row.points = u8(points);
    return row;
}

PersonRow person_row(const State& s, const Rules& r, const size_t i)
{
    PersonRow row;
    row.person = s.people[i];
    row.past = at_or_none(s.pasts, i);
    Person blank;
    blank.generation = row.person.generation;
    row.free = same(row.person, blank) && same(row.past, Past{});
    row.dream = object_of(r, row.past.dream);
    return row;
}

StoreRow store_row(const Store& store)
{
    StoreRow row{.place = store.place, .at = store.at};
    for (u32 i = 0; i < Limits::goods; ++i)
        row.shelves[i] = {u8(i), (store.ordered >> i & 1) != 0, store.days[i], store.index[i]};
    return row;
}

ZoneChunk zone_of(const State& s, const Rules& r)
{
    ZoneChunk zone{.seed = s.seed, .origin = s.origin, .now = s.now, .generation = s.generation,
        .people_option = s.people_option, .beasts_option = s.beasts_option, .clock = s.clock};
    for (size_t i = 0; i < s.regions.size(); ++i)
        zone.regions.push_back({Index(i), s.regions[i]});
    const size_t communities = r.communities.size();
    for (size_t i = 0; i < s.relations.size(); ++i)
        if (!same(s.relations[i], Relation{}))
            zone.relations.push_back({u8(i / communities), u8(i % communities), s.relations[i]});
    return zone;
}

WorldChunk world_of(const State& s, const Pending& pending, const Rules& r)
{
    WorldChunk w{.next_serial = s.next_serial, .next_company = s.next_company, .next_fight = s.next_fight,
        .next_entry = s.next_entry, .next_offer = s.next_offer, .next_intent = s.next_intent, .air = s.air,
        .player = s.player};
    const size_t communities = r.communities.size(), families = r.families.size(), columns = communities + families;
    for (size_t i = 0; i < s.populations.size(); ++i)
        w.populations.push_back({u8(i), s.populations[i], at_or_none(s.campaigns, i)});
    for (size_t i = 0; i < s.accounts.size(); ++i)
        if (!same(s.accounts[i], Account{}))
            w.accounts.push_back({Index(i / families), u8(i % families), s.accounts[i]});
    for (size_t i = 0; i < s.places.size(); ++i)
        if (!same(s.places[i], PlaceState{}))
            w.places.push_back({Index(i), s.places[i]});
    for (size_t i = 0; columns && (i + 1) * columns <= s.lines.size(); ++i)
    {
        const auto first = s.lines.begin() + ptrdiff_t(i * columns), last = first + ptrdiff_t(columns);
        if (std::any_of(first, last, [](const u8 admits) { return admits != 0; }))
            w.lines.push_back({Index(i), true, {first, last}});
    }
    for (size_t i = 0; i < s.hazards.size(); ++i)
        w.hazards.push_back({u8(i), s.hazards[i]});
    for (size_t i = 0; i < r.stories.size(); ++i)
    {
        const Story& story = r.stories[i];
        StoryRow row{.story = Index(i), .at = at_or_none(s.stories_at, i)};
        for (u32 of = 0; of < story.remarks; ++of)
            row.used.push_back(at_or_none(s.words_used, size_t(story.first_remark) + of));
        while (!row.used.empty() && !row.used.back())
            row.used.pop_back();
        if (row.at || !row.used.empty())
            w.stories.push_back(std::move(row));
    }
    for (const Store& store : s.stores)
        w.stores.push_back(store_row(store));
    w.companies.reserve(s.companies.size());
    for (size_t i = 0; i < s.companies.size(); ++i)
        w.companies.push_back(company_row(s, r, i));
    w.people.reserve(s.people.size());
    for (size_t i = 0; i < s.people.size(); ++i)
        w.people.push_back(person_row(s, r, i));
    for (const Talk& talk : s.talks)
        w.talks.push_back(talk);
    w.departed = s.departed, w.absent = s.absent, w.truces = s.truces, w.fights = s.fights;
    w.vacancies = s.vacancies, w.births = s.births, w.pursuits = s.pursuits, w.offers = s.offers;
    w.said = s.said, w.events = s.events, w.facts = pending.facts, w.intents = pending.intents;
    return w;
}

// Rows that sleep, outside a chunk: the size of each and its bytes.
xr_vector<u8> joined(const xr_vector<Slept>& all)
{
    xr_vector<u8> bytes;
    for (const Slept& one : all)
    {
        const u32 size = u32(one.bytes.size());
        const u8* const at = reinterpret_cast<const u8*>(&size);
        bytes.insert(bytes.end(), at, at + sizeof(size));
        bytes.insert(bytes.end(), one.bytes.begin(), one.bytes.end());
    }
    return bytes;
}

xr_vector<Slept> parted(std::span<const u8> bytes)
{
    xr_vector<Slept> all;
    for (u32 size = 0; bytes.size() > sizeof(size) && all.size() < Limits::sleeping; bytes = bytes.subspan(size))
    {
        std::memcpy(&size, bytes.data(), sizeof(size));
        bytes = bytes.subspan(sizeof(size));
        if (size > bytes.size() || size > most_record)
            break;
        all.emplace_back().bytes.assign(bytes.begin(), bytes.begin() + ptrdiff_t(size));
    }
    return all;
}

// ---- into the state -------------------------------------------------------------------------------------------------

enum class Opened : u8
{
    Good,
    Newer,
    Damaged
};

template <class Chunk>
Opened unseal(const std::span<const u8> bytes, Saved& book, Chunk& chunk, u32& is, xr_vector<char>* pool = nullptr)
{
    if (bytes.size() > most_bytes)
        return Opened::Damaged;
    In in{bytes, pool};
    if (!in.dated(is))
        return in.good() && is > version ? Opened::Newer : Opened::Damaged;
    tell_names(in, book.keys);
    fields(in, chunk);
    return in.good() && !in.left() ? Opened::Good : Opened::Damaged;
}

template <typename T>
bool lost(const T was, const T is)
{
    return was != none_of<T> && is == none_of<T>;
}

template <class Rows, class Field>
bool ascending(const Rows& table, const Field field)
{
    return std::ranges::adjacent_find(table, std::ranges::greater_equal{}, field) == table.end();
}

Store store_of(const StoreRow& row)
{
    Store store;
    store.place = row.place;
    store.at = row.at;
    for (const StoreRow::Shelf& shelf : row.shelves)
        if (shelf.good < Limits::goods)
        {
            store.days[shelf.good] = shelf.days;
            store.index[shelf.good] = shelf.index;
            store.ordered = u8(store.ordered | u32(shelf.ordered) << shelf.good);
        }
    return store;
}

// Puts what was read into a state of its own: rows of data find their place by name, what cannot be without a name that
// nobody brings goes to sleep, and what slept and has its names again wakes. The game's census comes after it and says
// who is there; so whoever wakes comes alone, and it joins him to his company again.
class Entering
{
    const Rules& r;
    const Map& m;
    const Present& m_present;
    Counts m_counts{};
    xr_vector<Slept> m_fresh, m_old;
    xr_vector<CompanyRow> m_companies; // that wake
    xr_vector<PersonRow> m_people;
    xr_vector<StoreRow> m_stores;
    xr_vector<u32> m_store_rows;       // of a saved row the one of today
    xr_vector<bool> m_slept;           // of the companies: it went to sleep
    xr_vector<u32> m_keys;             // of those that did
    xr_vector<Departed> m_left;        // people who did
    xr_vector<Index> m_astray;         // companies that have to be asked anew
    Communities m_communities = 0;     // that the save knows, and its regions: the days of the others are to begin
    xr_vector<bool> m_regions;
    bool m_waking = false, m_changed = false, m_good = true;

public:
    State s;

    Entering(const Rules& rules, const Map& map, const Present& present) : r(rules), m(map), m_present(present) {}

    [[nodiscard]] bool good() const { return m_good; }
    [[nodiscard]] xr_vector<u8> asleep()
    {
        // Older ones make room for what was still awake a moment ago.
        m_fresh.insert(m_fresh.end(), std::make_move_iterator(m_old.begin()), std::make_move_iterator(m_old.end()));
        if (m_fresh.size() > Limits::sleeping)
            m_fresh.resize(Limits::sleeping);
        return joined(m_fresh);
    }

    void run(const ZoneChunk& zone, const Saved& of_zone, WorldChunk& world, const Saved& of_world,
        JournalChunk& journal, const Saved& of_journal, Pending& pending)
    {
        const bool dated = !world.events.empty();
        head(zone, world, journal);
        if (Player player = world.player; fit(of_world, player))
            s.player = player;
        if (m_good)
            wake(world.asleep);
        named(of_zone, zone.regions), named(of_zone, zone.relations);
        named(of_world, world.populations), named(of_world, world.accounts), named(of_world, world.places);
        named(of_world, world.hazards), named(of_world, world.stories);
        lines(of_world, world.lines);
        stores(of_world, world.stores, dated);
        companies(of_world, world.companies);
        people(of_world, world.people);
        if (!m_good)
            return;
        members(world.companies, world.people);

        kept(of_world, world.departed, s.departed), kept(of_world, world.absent, s.absent);
        kept(of_world, world.truces, s.truces), kept(of_world, world.fights, s.fights);
        kept(of_world, world.births, s.births), kept(of_world, world.pursuits, s.pursuits);
        kept(of_world, world.offers, s.offers), kept(of_world, world.said, s.said);
        kept(of_journal, journal.entries, s.journal);
        kept(of_world, world.facts, pending.facts), kept(of_world, world.intents, pending.intents);
        vacancies(of_world, world.vacancies);
        talks(of_world, world.talks);
        events(of_world, world.events);
        m_good = m_good && ascending(s.departed, &Departed::serial) && ascending(s.said, &Said::number) &&
            ascending(s.journal, &Entry::number);
        if (m_good)
            settle(dated);
    }

private:
    template <class Row>
    bool fit(const Saved& book, Row& row)
    {
        Fit one{book, m_present, m_counts, s.text.size()};
        fields(one, row);
        m_good = m_good && one.good();
        m_changed = m_changed || (one.less() && !m_waking);
        return m_good && !one.lost();
    }

    template <class Row>
    void sleep(const Saved& book, const Row& row)
    {
        Out out{&book, &s.text};
        Sleeper any{row};
        fields(out, any);
        Slept slept;
        out.seal(slept.bytes);
        if (slept.bytes.size() <= most_record)
            m_fresh.push_back(std::move(slept));
    }

    void at(const Time time, const EventKind kind, const u32 who, const u8 generation = 0)
    {
        s.events.push_back({time, who, kind, generation, 0});
    }
    // As a new world begins its days (World.cpp).
    void first(const EventKind kind, const u32 who)
    {
        Dice dice{s.seed ^ (u64(u32(kind) | 0x100) << 32), who, s.now};
        at(s.now + dice.below(day), kind, who);
    }

    void head(const ZoneChunk& zone, const WorldChunk& world, JournalChunk& journal)
    {
        s.seed = zone.seed, s.origin = zone.origin, s.now = zone.now;
        s.generation = std::max(zone.generation, 1u);
        s.people_option = zone.people_option, s.beasts_option = zone.beasts_option;
        s.clock = zone.clock;
        s.next_serial = world.next_serial, s.next_company = world.next_company, s.next_fight = world.next_fight;
        s.next_entry = world.next_entry, s.next_offer = world.next_offer, s.next_intent = world.next_intent;
        s.air = world.air;
        s.text = std::move(journal.text);
        m_good = s.text.empty() || (!s.text.front() && !s.text.back());

        m_counts[u32(Table::People)] = u32(world.people.size());
        m_counts[u32(Table::Companies)] = u32(world.companies.size());
        m_counts[u32(Table::Vacancies)] = u32(world.vacancies.size());
        m_counts[u32(Table::Stores)] = u32(world.stores.size());

        const size_t communities = r.communities.size(), families = r.families.size();
        s.regions.resize(m.regions.size());
        s.relations.resize(communities * communities);
        s.populations.resize(communities);
        s.campaigns.resize(communities);
        s.accounts.resize(m.regions.size() * families);
        s.places.resize(m.places.size());
        s.lines.resize(m.places.size() * (communities + families));
        s.hazards.resize(r.hazards.size());
        s.stories_at.resize(r.stories.size());
        s.words_used.resize(r.remarks.size());
        m_regions.resize(m.regions.size());
    }

    // ---- rows by name

    void wake(xr_vector<Slept>& all)
    {
        m_waking = true;
        for (Slept& one : all)
        {
            const size_t pool = s.text.size();
            Saved book;
            Sleeper any;
            u32 is = 0;
            if (unseal(one.bytes, book, any, is, &s.text) != Opened::Good)
            {
                m_good = false;
                return;
            }
            book.find(m_present);
            const bool wakes = std::visit([&](const auto& raw) {
                auto now = raw;
                if (!fit(book, now))
                    return false;
                enter(now, raw);
                return true;
            }, any);
            if (!m_good)
                return;
            m_changed = m_changed || wakes;
            if (wakes)
                continue;
            s.text.resize(pool);
            m_old.push_back(std::move(one));
        }
        m_waking = false;
    }

    template <class Row>
    void named(const Saved& book, const xr_vector<Row>& all)
    {
        for (const Row& raw : all)
        {
            Row now = raw;
            if (fit(book, now))
                enter(now, raw);
            else if (m_good)
                sleep(book, raw);
            else
                return;
        }
    }

    void enter(const RegionRow& now, const RegionRow&)
    {
        if (now.region >= s.regions.size())
            return;
        s.regions[now.region] = now.state;
        if (!m_waking)
            m_regions[now.region] = true;
    }
    void enter(const RelationRow& now, const RelationRow&)
    {
        const size_t communities = r.communities.size();
        if (now.a < communities && now.b < communities)
            s.relations[now.a * communities + now.b] = now.state;
    }
    void enter(const PopulationRow& now, const PopulationRow& raw)
    {
        if (now.community >= s.populations.size())
            return;
        s.populations[now.community] = now.state;
        // Without its enemy, its stake or its base a war is over, and so is one that has slept.
        const Campaign &was = raw.war, &war = now.war;
        const bool over = m_waking || lost(was.attacker, war.attacker) || lost(was.defender, war.defender) ||
            lost(was.stake, war.stake) || lost(was.base, war.base);
        s.campaigns[now.community] = over ? Campaign{} : war;
        if (!m_waking)
            m_communities |= community_bit(now.community);
    }
    void enter(const AccountRow& now, const AccountRow&)
    {
        if (now.region < s.regions.size() && now.family < r.families.size())
            s.accounts[now.region * r.families.size() + now.family] = now.state;
    }
    void enter(const PlaceRow& now, const PlaceRow&)
    {
        if (now.place < s.places.size())
            s.places[now.place] = now.state;
    }
    void enter(const HazardRow& now, const HazardRow& raw)
    {
        if (now.hazard >= s.hazards.size())
            return;
        HazardState& state = s.hazards[now.hazard];
        state = now.state;
        // The one that raged over a level that is no more is past; the game tells the next.
        if (lost(raw.state.level, now.state.level))
            state = {.last = now.state.last};
    }
    void enter(const StoryRow& now, const StoryRow&)
    {
        if (now.story >= r.stories.size())
            return;
        s.stories_at[now.story] = now.at;
        const Story& story = r.stories[now.story];
        for (size_t i = 0; i < std::min<size_t>(now.used.size(), story.remarks); ++i)
            if (story.first_remark + i < s.words_used.size())
                s.words_used[story.first_remark + i] = now.used[i];
    }
    void enter(const StoreRow& now, const StoreRow&) { m_stores.push_back(now); }
    void enter(const CompanyRow& now, const CompanyRow&) { m_companies.push_back(now); }
    void enter(const PersonRow& now, const PersonRow& raw)
    {
        m_people.push_back(now);
        end_dream(m_people.back(), raw);
    }

    // Those of a place nobody brings are told by the census anew when it is there again.
    void lines(const Saved& book, const xr_vector<fact::Lines>& all)
    {
        const size_t columns = r.communities.size() + r.families.size();
        for (const fact::Lines& raw : all)
        {
            fact::Lines now = raw;
            if (fit(book, now) && now.place < s.places.size())
                std::ranges::copy(now.admitted, s.lines.begin() + ptrdiff_t(now.place * columns));
        }
    }

    void stores(const Saved& book, const xr_vector<StoreRow>& all, const bool dated)
    {
        for (const StoreRow& raw : all)
        {
            StoreRow now = raw;
            const bool here = fit(book, now);
            if (!m_good)
                return;
            m_store_rows.push_back(here && now.place != none ? u32(s.stores.size()) : no_row);
            if (!here)
                sleep(book, raw);
            else if (now.place != none)
                s.stores.push_back(store_of(now));
        }
        for (const StoreRow& row : m_stores)
        {
            if (row.place == none || std::ranges::find(s.stores, row.place, &Store::place) != s.stores.end())
                continue;
            if (dated)
                first(EventKind::Stock, u32(s.stores.size()));
            s.stores.push_back(store_of(row));
        }
    }

    // ---- companies and people

    void take(const size_t i, const CompanyRow& now)
    {
        Company& c = s.companies[i];
        c = now.company;
        c.loads = now.good == none8 ? 0 : u32(now.good) << 24 | (now.company.loads & 0xffffff);
        // A map that was made anew may have its place at another point.
        if (c.way != Way::Walks && c.way != Way::Gone && c.place != none && c.vertex != m.places[c.place].vertex)
        {
            c.vertex = m.places[c.place].vertex;
            m_changed = true;
        }
        s.routes[i] = now.route;
        s.known[i] = now.known;
    }

    void companies(const Saved& book, const xr_vector<CompanyRow>& all)
    {
        s.companies.resize(all.size());
        s.routes.resize(all.size());
        s.known.resize(all.size());
        m_slept.resize(all.size());
        for (size_t i = 0; i < all.size(); ++i)
        {
            const Company& was = all[i].company;
            Company& c = s.companies[i];
            c.way = Way::Gone;
            c.generation = was.generation;
            if (all[i].free)
                continue;
            CompanyRow now = all[i];
            if (fit(book, now))
            {
                take(i, now);
                if (lost(was.outing, c.outing))
                    c.purpose = 0, c.stage = 0;
                for (u32 at_point = 0; at_point < now.route.count; ++at_point)
                    if (lost(all[i].route.points[at_point], now.route.points[at_point]))
                        s.routes[i] = {};
                if (lost(was.place, c.place) || lost(was.goal, c.goal) || lost(was.vertex, c.vertex) ||
                    lost(was.to, c.to))
                    m_astray.push_back(Index(i));
                continue;
            }
            if (!m_good)
                return;
            ++c.generation; // what was dated for it is void
            if (was.way == Way::Gone)
                continue;
            m_slept[i] = true;
            m_keys.push_back(was.key);
            CompanyRow single = all[i];
            single.company.first = single.company.with = none;
            sleep(book, single);
        }
    }

    static void end_dream(PersonRow& now, const PersonRow& raw)
    {
        const u32 nothing = now.dream == About::Community ? u32(none8) : u32(none);
        const bool aimless = now.dream != About::Number && raw.past.dream_object != nothing &&
            now.past.dream_object == nothing;
        if (aimless || lost(raw.past.dream, now.past.dream))
            now.past.dream = none8, now.past.dream_object = 0;
    }

    void people(const Saved& book, const xr_vector<PersonRow>& all)
    {
        s.people.resize(all.size());
        s.pasts.resize(all.size());
        for (size_t i = 0; i < all.size(); ++i)
        {
            const Person& was = all[i].person;
            Person& p = s.people[i];
            p.generation = was.generation;
            if (all[i].free)
                continue;
            PersonRow now = all[i];
            if (fit(book, now))
            {
                end_dream(now, all[i]);
                p = now.person;
                s.pasts[i] = now.past;
                continue;
            }
            if (!m_good)
                return;
            ++p.generation;
            if (!was.alive())
                continue;
            m_left.push_back({was.serial, all[i].past.name, 0});
            PersonRow single = all[i];
            single.person.company = single.person.next = none;
            single.person.seat = ~0u;
            sleep(book, single);
        }
    }

    // The lists of the people of each company without those who sleep. A list that comes round again ends there.
    void members(const xr_vector<CompanyRow>& told, const xr_vector<PersonRow>& persons)
    {
        xr_vector<bool> linked(persons.size());
        for (size_t i = 0; i < told.size(); ++i)
        {
            Company& c = s.companies[i];
            if (c.way == Way::Gone)
                continue;
            c.first = none;
            Index last = none;
            u32 count = 0;
            bool leads = false, fewer = false;
            for (Index at_row = told[i].company.first; at_row != none; at_row = persons[at_row].person.next)
            {
                if (c.family != none8 || linked[at_row] || persons[at_row].free || persons[at_row].person.company != i)
                    break;
                linked[at_row] = true;
                Person& p = s.people[at_row];
                if (!p.alive())
                {
                    fewer = true;
                    continue;
                }
                p.next = none;
                (last == none ? c.first : s.people[last].next) = at_row;
                last = at_row;
                leads = leads || p.marks & Marks::Leads;
                ++count;
            }
            if (c.family == none8)
                c.count = u8(std::min(count, 0xffu));
            if (fewer && !leads && c.first != none)
                s.people[c.first].marks |= Marks::Leads;
            if (c.with != none && m_slept[c.with])
            {
                c.with = none;
                m_astray.push_back(Index(i));
            }
        }
        // Whose company sleeps waits for the squad the census names.
        for (size_t i = 0; i < s.people.size(); ++i)
            if (!linked[i] && s.people[i].company != none)
                alone(s.people[i]);
    }

    static void alone(Person& p)
    {
        p.company = p.next = none;
        p.seat = ~0u;
        p.activity = none8;
        p.from = p.until = 0;
        p.marks = u8(p.marks & ~(Marks::Leads | Marks::Online));
        ++p.generation;
    }

    void wake_companies()
    {
        for (const CompanyRow& row : m_companies)
        {
            const u32 key = row.company.key;
            // (While it slept its object number may have been given to another.)
            const auto same = [&](const Company& c) {
                return c.key == key || (c.way != Way::Gone && c.object == row.company.object && c.object != 0xffff);
            };
            if (row.free || !key || key >= s.next_company || std::ranges::any_of(s.companies, same))
                continue;
            const auto spot = std::ranges::find(s.companies, Way::Gone, &Company::way);
            const size_t i = size_t(spot - s.companies.begin());
            if (i >= Limits::companies)
                return;
            if (i == s.companies.size())
                s.companies.emplace_back(), s.routes.emplace_back(), s.known.emplace_back();
            const u8 generation = s.companies[i].generation;
            take(i, row);
            Company& c = s.companies[i];
            c.generation = generation;
            c.first = c.with = c.goal = none;
            c.flags = u16(c.flags & ~(Flags::Online | Flags::Led | Flags::Awaits | Flags::Camping | Flags::Hides |
                Flags::Home | Flags::Captive));
            c.outing = c.hazard = none8;
            c.stage = 0, c.purpose = 0, c.missed = 0;
            if (c.family == none8)
                c.count = 0;
            c.way = Way::Stays;
            m_astray.push_back(Index(i));
        }
    }

    void wake_people()
    {
        for (const PersonRow& row : m_people)
        {
            const Serial serial = row.person.serial;
            const auto same = [&](const Person& p) {
                return p.serial == serial || (p.alive() && p.object == row.person.object && p.object != 0xffff);
            };
            if (row.free || !row.person.alive() || serial <= the_player || serial >= s.next_serial ||
                std::ranges::any_of(s.people, same))
                continue;
            const auto spot = std::ranges::find(s.people, nobody, &Person::serial);
            const size_t i = size_t(spot - s.people.begin());
            if (i >= Limits::people)
                return;
            if (i == s.people.size())
                s.people.emplace_back(), s.pasts.emplace_back();
            const u8 generation = s.people[i].generation;
            s.people[i] = row.person;
            s.people[i].generation = generation;
            alone(s.people[i]);
            s.pasts[i] = row.past;
            std::erase_if(s.departed, [&](const Departed& gone) { return gone.serial == serial; });
        }
    }

    // ---- the other tables

    // Without a name it cannot be without a row of these is let go.
    template <class Row>
    void kept(const Saved& book, const xr_vector<Row>& all, xr_vector<Row>& into)
    {
        into.reserve(all.size());
        for (const Row& raw : all)
        {
            Row now = raw;
            if (fit(book, now))
                into.push_back(std::move(now));
            else if (!m_good)
                return;
        }
    }

    // Births and events name them by index: one that is over keeps its row.
    void vacancies(const Saved& book, const xr_vector<Vacancy>& all)
    {
        for (const Vacancy& raw : all)
        {
            Vacancy now = raw;
            s.vacancies.push_back(fit(book, now) ? now : Vacancy{});
        }
    }

    // One without its story is ended by air::size.
    void talks(const Saved& book, const xr_vector<Talk>& all)
    {
        for (const Talk& raw : all)
        {
            Talk now = raw;
            if (!fit(book, now))
                now.row = none;
            s.talks.push_back(now);
        }
    }

    void events(const Saved& book, const xr_vector<Event>& all)
    {
        for (Event event : all)
        {
            if (!fit(book, event))
                continue;
            if (event.kind == EventKind::Stock && event.who < m_store_rows.size())
                event.who = m_store_rows[event.who];
            if (event.who != no_row && (event.kind != EventKind::HazardAt || event.extra != none))
                s.events.push_back(event);
        }
    }

    // ---- what follows from the rows

    void settle(const bool dated)
    {
        std::erase_if(s.said, [&](const Said& line) {
            return line.text >= r.texts.size() || (line.flags & EntryFlags::Good && line.about >= Limits::goods);
        });
        for (Fight& fight : s.fights)
            for (auto& side : fight.sides)
                for (Index& company : side)
                    if (company != none && m_slept[company])
                        company = none;
        const auto sleeps = [&](const u32 key) { return std::ranges::find(m_keys, key) != m_keys.end(); };
        std::erase_if(s.truces, [&](const Truce& truce) { return sleeps(truce.a) || sleeps(truce.b); });
        std::erase_if(s.pursuits, [&](const Pursuit& pursuit) { return sleeps(pursuit.company); });
        for (const Departed& gone : m_left)
            if (const auto spot = std::ranges::lower_bound(s.departed, gone.serial, {}, &Departed::serial);
                spot == s.departed.end() || spot->serial != gone.serial)
                s.departed.insert(spot, gone);

        wake_companies();
        wake_people();
        std::ranges::sort(m_astray);
        m_astray.erase(std::unique(m_astray.begin(), m_astray.end()), m_astray.end());
        for (const Index company : m_astray)
            ask(company);
        lists();
        if (m_changed)
            recount();
        if (dated)
            begin_days();
        const auto later = [](const Event& a, const Event& b) { return b < a; };
        if (!std::ranges::is_heap(s.events, later))
            std::ranges::make_heap(s.events, later);
        s.index();
    }

    // Where it was, where it went or whom it went with is no more: it is asked in a minute what it does now.
    void ask(const Index company)
    {
        Company& c = s.companies[company];
        if (c.way == Way::Gone || c.way == Way::Fights)
            return;
        if (c.way == Way::Stays && c.place == none)
            c.way = Way::Walks;
        if (c.vertex == none && c.place != none)
            c.vertex = m.places[c.place].vertex;
        c.to = none;
        c.left = s.now;
        c.until = c.way == Way::Stays ? s.now + minute : hour; // on the way: how long it will stay
        s.routes[company] = {};
        ++c.generation;
        if (c.flags & (Flags::Held | Flags::Player))
            return;
        const bool by_itself = c.way == Way::Walks && !(c.flags & Flags::Online);
        at(s.now + minute, by_itself ? EventKind::Leg : EventKind::Stay, company, c.generation);
    }

    // As World makes them: of two who have one seat the first keeps it, companies lie in the order of their rows.
    void lists()
    {
        s.seats.assign(m.seats.size(), nobody);
        s.first_at.assign(m.vertices.size(), none);
        for (Person& p : s.people)
        {
            if (!p.alive() || p.seat >= s.seats.size() || s.seats[p.seat] != nobody)
                p.seat = ~0u;
            else
                s.seats[p.seat] = p.serial;
        }
        for (size_t i = s.companies.size(); i--;)
        {
            Company& c = s.companies[i];
            c.beside = none;
            if (c.way == Way::Gone || c.vertex >= s.first_at.size())
                continue;
            c.beside = s.first_at[c.vertex];
            s.first_at[c.vertex] = Index(i);
        }
    }

    // Places and communities have lost some, or some are back.
    void recount()
    {
        const auto add = [](u8& count, const u32 more) { count = u8(std::min(count + more, 0xffu)); };
        for (PlaceState& state : s.places)
            state.stay = state.coming = state.beasts = state.garrison = 0;
        for (const Company& c : s.companies)
        {
            if (c.way == Way::Gone)
                continue;
            if (c.goal < s.places.size() && c.goal != c.place)
                add(s.places[c.goal].coming, 1);
            if (c.place >= s.places.size() || c.way == Way::Walks || c.vertex != m.places[c.place].vertex)
                continue;
            PlaceState& state = s.places[c.place];
            add(state.stay, 1);
            if (c.family != none8)
                add(state.beasts, 1);
            else if (state.owner != none8 && c.community == state.owner)
                add(state.garrison, c.count);
        }
        for (Population& population : s.populations)
            population.alive = 0;
        for (const Person& p : s.people)
            if (p.alive() && p.community < s.populations.size())
                ++s.populations[p.community].alive;
    }

    // Of communities and regions the save does not know or had asleep.
    void begin_days()
    {
        for (u32 i = 0; i < r.communities.size(); ++i)
        {
            if (m_communities & community_bit(u8(i)))
                continue;
            first(EventKind::Arrivals, i);
            if (r.communities[i].council != Council::None)
                first(EventKind::Council, i);
        }
        for (u32 i = 0; i < m_regions.size(); ++i)
            if (!m_regions[i])
                first(EventKind::Region, i);
    }
};
} // namespace

void write(const State& s, const Pending& pending, const Rules& r, const Map& m, const std::span<const u8> asleep,
    Bytes& bytes)
{
    const Present present{r, m};
    const auto seal = [&](auto&& chunk, xr_vector<u8>& into) {
        Out out{&present};
        fields(out, chunk);
        out.seal(into);
    };
    WorldChunk world = world_of(s, pending, r);
    world.asleep = parted(asleep);
    seal(zone_of(s, r), bytes.zone);
    seal(world, bytes.world);
    seal(JournalChunk{s.text, s.journal}, bytes.journal);
    bytes.asleep = joined(world.asleep);
}

bool read(const Bytes& bytes, const Rules& r, const Map& m, State& s, Pending& pending, xr_vector<u8>& asleep,
    xr_string& why)
{
    const auto opens = [&](const xr_vector<u8>& from, const pcstr id, Saved& book, auto& chunk) {
        u32 is = 0;
        const Opened opened = unseal(from, book, chunk, is);
        string128 said;
        if (opened == Opened::Newer)
            xr_sprintf(said, "%s: version %u is newer than %u, the last this build knows", id, is, version);
        else if (opened == Opened::Damaged)
            xr_sprintf(said, "%s: damaged, %zu bytes", id, from.size());
        else
            return true;
        why = said;
        return false;
    };
    Saved of_zone, of_world, of_journal;
    ZoneChunk zone;
    WorldChunk world;
    JournalChunk journal;
    if (!opens(bytes.zone, "LFZ1", of_zone, zone) || !opens(bytes.world, "LFW1", of_world, world) ||
        !opens(bytes.journal, "LFJ1", of_journal, journal))
        return false;

    const Present present{r, m};
    for (Saved* const book : {&of_zone, &of_world, &of_journal})
        book->find(present);
    Pending unfinished;
    Entering all{r, m, present};
    all.run(zone, of_zone, world, of_world, journal, of_journal, unfinished);
    if (!all.good())
    {
        string64 said;
        xr_sprintf(said, "LFW1: an index lies outside its table");
        why = said;
        return false;
    }
    s = std::move(all.s);
    pending = std::move(unfinished);
    asleep = all.asleep();
    return true;
}

void write(const std::span<const Fact> facts, xr_vector<u8>& bytes)
{
    Out out;
    out.number(version);
    xr_vector<Fact> all(facts.begin(), facts.end());
    rows(out, all);
    bytes = out.take();
}

bool read(const std::span<const u8> bytes, xr_vector<Fact>& facts)
{
    In in{bytes, nullptr, true};
    u32 is = 0;
    xr_vector<Fact> all;
    const bool dated = in.dated(is);
    if (dated)
        rows(in, all);
    if (!dated || !in.good() || in.left())
        return false;
    facts = std::move(all);
    return true;
}
} // namespace life::record

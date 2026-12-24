// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <shared_mutex>
#include <string_view>

#include "LocatorAPI.h"
#include "xrCommon/xr_hash_map.h"

// The names the file system knows. A name is found by its hash and listed by its beginning, in the order of its
// bytes. Any thread may ask while another one adds: a record stays where it is for good, a removed one is only marked,
// and is the same record again, with the same `name` pointer, when the name comes back.
class CLocatorAPI::FileIndex : Noncopyable
{
public:
    // nullptr when there is no such file.
    [[nodiscard]] file* find(std::string_view name) const;

    // Adds the file or gives a known one the new contents; `added` says which.
    file* add(const file& description, bool& added);
    void remove(file& record);

    // Everything whose name begins with `prefix`, the entry of that very name first.
    [[nodiscard]] xr_vector<file*> beginning_with(std::string_view prefix);

    [[nodiscard]] size_t size() const { return m_size; }

private:
    struct Hash
    {
        using is_transparent = void;
        size_t operator()(std::string_view name) const;
        size_t operator()(const file* record) const { return (*this)(std::string_view(record->name)); }
    };
    struct Equal
    {
        using is_transparent = void;
        static std::string_view name(const file* record) { return record->name; }
        static std::string_view name(std::string_view text) { return text; }
        bool operator()(const auto& a, const auto& b) const { return name(a) == name(b); }
    };

    static constexpr size_t RECORDS = 1024;
    static constexpr size_t NAMES = 256 * 1024;

    mutable std::shared_mutex m_lock;
    phmap::flat_hash_set<file*, Hash, Equal> m_table;
    xr_vector<std::unique_ptr<file[]>> m_records;
    xr_vector<std::unique_ptr<char[]>> m_names;
    size_t m_record_count{};
    size_t m_names_left{};
    char* m_names_end{};
    size_t m_size{};

    // Sorted by name but for the last `m_unsorted`: a listing puts those in their places first.
    xr_vector<file*> m_sorted;
    size_t m_unsorted{};

    [[nodiscard]] pcstr keep_name(std::string_view name);
    void sort();
};

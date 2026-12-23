// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <flat_map>

#include "xr_vector.h"

// Sorted keys in one array and the values in another: a map for what is filled once and asked for often. Iterators and
// references do not outlive a change, and a loop takes its elements as `const auto&` or `auto&&`.
template <typename Key, typename Value, typename Less = std::less<Key>>
using xr_flat_map = std::flat_map<Key, Value, Less, xr_vector<Key>, xr_vector<Value>>;

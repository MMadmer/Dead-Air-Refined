#pragma once
#include <map>
#include "xr_allocator.h"

template <typename K, class V, class P = std::less<K>, typename allocator = xr_allocator<std::pair<const K, V>>>
using xr_map = std::map<K, V, P, allocator>;

template <typename K, class V, class P = std::less<K>, typename allocator = xr_allocator<std::pair<const K, V>>>
using xr_multimap = std::multimap<K, V, P, allocator>;

#define DEF_MAP(N, K, T)\
    using N = xr_map<K, T>;\
    using N##_it = N::iterator;

#define DEFINE_MAP(K, T, N, I)\
    using N = xr_map<K, T>;\
    using I = N::iterator;

#define DEFINE_MAP_PRED(K, T, N, I, P)\
    using N = xr_map<K, T, P>;\
    using I = N::iterator;

#define DEFINE_MMAP(K, T, N, I)\
    using N = xr_multimap<K, T>;\
    using I = N::iterator;

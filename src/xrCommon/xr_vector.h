#pragma once
#include <vector>
#include "xr_allocator.h"

template <typename T, typename allocator = xr_allocator<T>>
using xr_vector = std::vector<T, allocator>;

// Gives the memory of containers back: `v = {}` assigns an empty list to a vector and keeps its capacity.
template <typename... Containers>
void xr_release(Containers&... containers)
{
    (Containers().swap(containers), ...);
}

#define DEF_VECTOR(N, T)\
    using N = xr_vector<T>;\
    using N##_it = N::iterator;

#define DEFINE_VECTOR(T, N, I)\
    using N = xr_vector<T>;\
    using I = N::iterator;

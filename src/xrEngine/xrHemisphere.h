#pragma once

#include <span>

// The dome the clouds are drawn on: its points and the triangles over them.
std::span<const Fvector> xrHemisphereVertices();
std::span<const u16> xrHemisphereIndices();

#pragma hlsl 2021
#ifndef DA_IMPOSTOR_H
#define DA_IMPOSTOR_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pictures of an impostor (docs/dead-air/CLUSTERS.md "Impostors"), in one place for two compilers: the renderer draws
// them (da_impostors.cpp), the card reads them (da_impostor_card.h), src/tests/impostor_tests.cpp proves that a direction
// finds the picture taken along it.
//
// A picture is taken along a direction of the model's space, its side the same length as every other of its impostor. The
// views are DA_IMPOSTOR_GRID x DA_IMPOSTOR_GRID directions round the whole model, the cells of an octahedral map; a shell
// is the six faces of the model's box. An atlas is cut into places DA_IMPOSTOR_PLACE_W x DA_IMPOSTOR_PLACE_H: a shell
// lies in one, the views in two, one under the other.
//
// Written as da_wind_core.h is: the scalar subset the two languages share, no #include.

#ifdef __cplusplus
#define DA_IMPOSTOR_FUNC inline
#define DA_IMPOSTOR_OUT(name) float& name
#define DA_IMPOSTOR_CELL(name) int& name
#define DA_IMPOSTOR_SQRT(a) std::sqrt(a)
#else
#define DA_IMPOSTOR_FUNC
#define DA_IMPOSTOR_OUT(name) out float name
#define DA_IMPOSTOR_CELL(name) inout int name
#define DA_IMPOSTOR_SQRT(a) sqrt(a)
#endif
#define DA_IMPOSTOR_ABS(a) ((a) < 0.0f ? -(a) : (a))

#define DA_IMPOSTOR_SIDE 2048
#define DA_IMPOSTOR_PLACE_W 256
#define DA_IMPOSTOR_PLACE_H 128
#define DA_IMPOSTOR_COLUMNS 8
#define DA_IMPOSTOR_PLACES 128
#define DA_IMPOSTOR_GRID 8
// The side of a view's picture and of a shell's, in texels; the levels of the atlas.
#define DA_IMPOSTOR_VIEW 32
#define DA_IMPOSTOR_WALL 64
#define DA_IMPOSTOR_WALLS 6
#define DA_IMPOSTOR_WALL_COLUMNS 4
#define DA_IMPOSTOR_LEVELS 4

// The corner of a place in the atlas, in places. The views' two places are an even one and the next.
DA_IMPOSTOR_FUNC int da_impostor_column(int place) { return (place >> 1) % DA_IMPOSTOR_COLUMNS; }
DA_IMPOSTOR_FUNC int da_impostor_row(int place) { return (place >> 1) / DA_IMPOSTOR_COLUMNS * 2 + (place & 1); }

// From the model towards the eye of the view of a cell.
DA_IMPOSTOR_FUNC void da_impostor_way(int x, int y, DA_IMPOSTOR_OUT(way_x), DA_IMPOSTOR_OUT(way_y), DA_IMPOSTOR_OUT(way_z))
{
    const float a = (float(x) + 0.5f) * 2.0f / float(DA_IMPOSTOR_GRID) - 1.0f;
    const float b = (float(y) + 0.5f) * 2.0f / float(DA_IMPOSTOR_GRID) - 1.0f;
    const float up = 1.0f - DA_IMPOSTOR_ABS(a) - DA_IMPOSTOR_ABS(b);
    const float p = up < 0.0f ? (1.0f - DA_IMPOSTOR_ABS(b)) * (a < 0.0f ? -1.0f : 1.0f) : a;
    const float q = up < 0.0f ? (1.0f - DA_IMPOSTOR_ABS(a)) * (b < 0.0f ? -1.0f : 1.0f) : b;
    const float scale = 1.0f / DA_IMPOSTOR_SQRT(p * p + up * up + q * q);
    way_x = p * scale;
    way_y = up * scale;
    way_z = q * scale;
}

// Where a direction falls on the grid, a cell's own at whole numbers.
DA_IMPOSTOR_FUNC void da_impostor_grid(float x, float y, float z, DA_IMPOSTOR_OUT(across), DA_IMPOSTOR_OUT(down))
{
    const float scale = 1.0f / (DA_IMPOSTOR_ABS(x) + DA_IMPOSTOR_ABS(y) + DA_IMPOSTOR_ABS(z));
    const float a = x * scale, b = z * scale;
    const float p = y < 0.0f ? (1.0f - DA_IMPOSTOR_ABS(b)) * (a < 0.0f ? -1.0f : 1.0f) : a;
    const float q = y < 0.0f ? (1.0f - DA_IMPOSTOR_ABS(a)) * (b < 0.0f ? -1.0f : 1.0f) : b;
    across = (p * 0.5f + 0.5f) * float(DA_IMPOSTOR_GRID) - 0.5f;
    down = (q * 0.5f + 0.5f) * float(DA_IMPOSTOR_GRID) - 0.5f;
}

// The cell past an edge of the map is the one that lies over that edge on the sphere.
DA_IMPOSTOR_FUNC void da_impostor_wrap(DA_IMPOSTOR_CELL(x), DA_IMPOSTOR_CELL(y))
{
    const int last = DA_IMPOSTOR_GRID - 1;
    if (x < 0 || x > last)
    {
        x = x < 0 ? 0 : last;
        y = last - y;
    }
    if (y < 0 || y > last)
    {
        y = y < 0 ? 0 : last;
        x = last - x;
    }
}

// The same for a face of the box: +x, -x, +y, -y, +z, -z.
DA_IMPOSTOR_FUNC void da_impostor_wall(int wall, DA_IMPOSTOR_OUT(way_x), DA_IMPOSTOR_OUT(way_y), DA_IMPOSTOR_OUT(way_z))
{
    const float side = (wall & 1) != 0 ? -1.0f : 1.0f;
    way_x = wall / 2 == 0 ? side : 0.0f;
    way_y = wall / 2 == 1 ? side : 0.0f;
    way_z = wall / 2 == 2 ? side : 0.0f;
}

// The right of a picture taken from a direction; its top is right x way.
DA_IMPOSTOR_FUNC void da_impostor_right(float x, float y, float z, DA_IMPOSTOR_OUT(right_x), DA_IMPOSTOR_OUT(right_y), DA_IMPOSTOR_OUT(right_z))
{
    const bool level = DA_IMPOSTOR_ABS(y) < 0.99f;
    const float a = level ? -z : y, b = level ? 0.0f : -x, c = level ? x : 0.0f;
    const float scale = 1.0f / DA_IMPOSTOR_SQRT(a * a + b * b + c * c);
    right_x = a * scale;
    right_y = b * scale;
    right_z = c * scale;
}

#endif // DA_IMPOSTOR_H

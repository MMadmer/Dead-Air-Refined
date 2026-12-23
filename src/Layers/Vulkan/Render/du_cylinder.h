#pragma once

#define DU_CYLINDER_NUMVERTEX 26
#define DU_CYLINDER_NUMFACES 48
#define DU_CYLINDER_NUMLINES 30 // 36

namespace xray::render
{
extern Fvector du_cylinder_vertices[];
extern u16 du_cylinder_faces[];
extern u16 du_cylinder_lines[];
} // namespace xray::render

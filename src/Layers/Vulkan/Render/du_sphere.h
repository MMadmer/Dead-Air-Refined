#pragma once

#define DU_SPHERE_NUMVERTEX 92
#define DU_SPHERE_NUMFACES 180
#define DU_SPHERE_NUMVERTEXL 60
#define DU_SPHERE_NUMLINES 60

namespace xray::render
{
extern Fvector du_sphere_vertices[];
extern u16 du_sphere_faces[];
extern Fvector du_sphere_verticesl[];
extern u16 du_sphere_lines[];
} // namespace xray::render

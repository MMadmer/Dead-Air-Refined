// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/BoneSet.h"

namespace CDB
{
class TRI;
}

namespace xray::render
{
class CBackend;
class CKinematics;

// The marks bullets, blood and explosions leave (docs/dead-air/VULKAN_RENDERER.md 20): boxes projecting their pictures
// into the G-buffer, on the level or carried by a body - a door, a car, the bones of a creature. The picture and its
// blend come from the shader a mark is made with. They may be added on any thread.

// On a triangle of the level.
void da_decals_add(const ref_shader& look, const CDB::TRI& face, const Fvector* vertices, const Fvector& point, float size);
// On the skin of a body where the ray meets it; `transform` is the body's own and lives as long as its visual is drawn.
void da_decals_add(const ref_shader& look, CKinematics& body, const Fmatrix& transform, const Fvector& from,
    const Fvector& direction, float size);
// The marks of a visual that goes.
void da_decals_remove(CKinematics& body);
// Those that hang on what the body has lost.
void da_decals_remove(CKinematics& body, const BoneSet& gone);
// The level changed inside the box: the marks there with nothing under them any more.
void da_decals_remove(const Fbox& changed);
void da_decals_clear();
// The marks, and everything of the device's.
void da_decals_reset();
// Into the G-buffer the scene's geometry finished, its depth copied (CRenderTarget::copy_depth).
void da_decals_draw(CBackend& cmd_list);
} // namespace xray::render

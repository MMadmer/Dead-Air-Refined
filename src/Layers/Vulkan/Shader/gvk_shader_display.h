// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scene's targets hold linear light at the frame's exposure (docs/dead-air/OUTPUT_TRANSFORM.md). A pixel shader that
// states "#pragma hlsl 2021" writes that light itself; one that does not - the original game's, a mod's - writes the colour a
// display shows, and its result is taken into the scene as the light the output transform makes the same colour of
// (da_scene_output.h).
//
// The file that holds the entry decides. A file that only sets another shader up ("#define SOFT", "#include "water.ps"") is
// what that shader is: a mod may bring either of the two. What the shader reads of the scene is one picture for all of its
// files, so a header that reads it and states no light - the original's or a mod's in the place of the game's - has the whole
// shader given a display's colours; the entry goes on writing what it states.
#pragma once

#include <string>
#include <string_view>

namespace gvk::shader
{
class Sources;

// Whether the shader is made for the scene's light, all that it includes with it. One without an entry is taken at its own
// word.
bool StatesLight(std::string_view source, const Sources& sources);

// The source of a shader that writes a display's colour, its result passed through da_scene_output - or through
// da_scene_output_light, where the shader takes that result from the engine's tonemap(), which gives light. The result is
// the entry's own colour, or the member of the first target in a structure the text defines. The text defines
// DA_SCENE_DISPLAYED for all that works on what the shader reads of the scene, which the renderer gives it in a display's
// colours (CRenderTarget::scene_for); of a shader whose header alone asks for that, it is all that changes.
// False, and `out` is left as it is, for a shader that StatesLight and for one whose entry gives neither colour.
// `out` may be the text `source` looks into. The renderer and GrizzlyShaders compile, and name in the caches, the result.
bool TakeIntoScene(std::string_view source, const Sources& sources, std::string& out);
} // namespace gvk::shader

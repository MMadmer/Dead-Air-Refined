// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scene's targets hold linear light at the frame's exposure (docs/dead-air/OUTPUT_TRANSFORM.md). A pixel shader whose
// entry stands in a file that states "#pragma hlsl 2021" writes that light itself; one whose entry does not - the original
// game's, a mod's - writes the colour a display shows, and its result is taken into the scene as the light the output
// transform makes the same colour of (da_scene_output.h).
#pragma once

#include <string>
#include <string_view>

namespace gvk::shader
{
class Sources;

struct SceneShader
{
    bool display = false; // its entry writes a display's colour, and expects one of the pictures of the scene it reads
    std::string source;   // the text to compile, with the way into the scene; empty when the shader's own stands
};

// The file that defines the entry decides, whichever file includes it: water_soft.ps is water.ps with a macro. The way into
// the scene is da_scene_output around the entry - da_scene_output_light, where the entry's file takes its light from the
// engine's tonemap(). An entry with several targets is led there by its first one, when its file defines the structure it
// returns. An included file whose entry is led stands in the text in the place of its #include. `path` is the SourcePath of
// the source, which looks for its includes in the shader folder. The renderer and GrizzlyShaders compile, and name in the
// caches, the result.
SceneShader TakeIntoScene(const std::string& path, std::string_view source, Sources& sources);
} // namespace gvk::shader

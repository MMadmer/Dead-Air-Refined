// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the loading of a model leaves to the game thread (docs/dead-air/ASSETS.md, "Models"). The engine's tables of shaders
// and geometries are that thread's, so a model that is loaded under an Open writes down which it needs, and each is made by a
// step of its own. What is loaded without one - the visuals of a level - makes them at once.
#pragma once

#include <functional>

namespace xray::render
{
struct DaAutoLod;

class ModelRest
{
public:
    // Whatever this thread loads while it lives leaves its rest here.
    class Open
    {
    public:
        explicit Open(ModelRest& rest);
        ~Open();
        Open(const Open&) = delete;
        Open& operator=(const Open&) = delete;

    private:
        ModelRest* m_outer;
    };

    // The visuals', as they load. What they pass has to stay where it is until the rest is made.
    static void surface(ref_shader& into, pcstr shader, pcstr textures);
    static void level_surface(ref_shader& into, int id);
    static void geometry(ref_geom& into, const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib);
    static void geometry(ref_geom& into, u32 fvf, VertexBufferHandle vb, IndexBufferHandle ib);
    static void chain(DaAutoLod* lod, const ref_geom& geometry);
    // The surfaces named from here on take the vertices of a skeleton.
    static void skinned(bool on);
    // The model cannot be made; without an Open the game ends here.
    static void fail(pcstr format, ...);

    // The game thread's: makes the next of what is left, true when nothing is.
    bool step();
    [[nodiscard]] const xr_string& failure() const { return m_failure; }

private:
    using Step = std::function<void()>;

    static thread_local ModelRest* s_open;

    xr_vector<Step> m_steps;
    size_t m_next{};
    xr_string m_failure;
    bool m_skinned{};
};
} // namespace xray::render

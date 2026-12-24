// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "SceneOutput.h"

#include "Layers/Vulkan/Render/ResourceManager.h"

namespace xray::render::scene_output
{
namespace
{
const gvk::RenderTargetView* g_scene = nullptr; // while a stage is open

class SceneOutSetup : public R_draw_setup
{
public:
    explicit SceneOutSetup(bool light) : m_light(light ? 1.f : 0.f) {}
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, into_scene(cmd_list.get_RT(), g_scene) ? 1.f : 0.f, m_light, 0.f, 0.f);
    }

private:
    float m_light;
};
SceneOutSetup g_light(true);
SceneOutSetup g_share(false);

// The first target of a command list is another one: the table of constants in place is told.
void target_changed(CBackend& cmd_list)
{
    if (R_constant* out = cmd_list.get_c("da_scene_out"); out && out->handler)
        out->handler->setup(cmd_list, out);
}
} // namespace

void register_constants(CResourceManager& resources) { resources.RegisterConstantSetup("da_scene_out", &g_light); }

R_constant_setup* share_setup() { return &g_share; }

// The constants of a table are set when it is bound, so the table in place is dropped where the stage turns.
Stage::Stage(CBackend& cmd_list, const gvk::RenderTargetView* scene) : m_cmd_list(cmd_list)
{
    g_scene = scene;
    CBackend::first_target_changed = target_changed;
    m_cmd_list.set_Constants(nullptr);
}

Stage::~Stage()
{
    g_scene = nullptr;
    CBackend::first_target_changed = nullptr;
    m_cmd_list.set_Constants(nullptr);
}
} // namespace xray::render::scene_output

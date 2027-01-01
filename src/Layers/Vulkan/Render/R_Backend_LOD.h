#pragma once

namespace xray::render
{
class R_LOD
{
public:
    R_constant* c_LOD;
    // da_fade (da_fade.h): the share of a visual's pixels drawn while it crosses its draw distance.
    R_constant* c_fade;

public:
    explicit R_LOD(CBackend& cmd_list_in);

    void unmap() { c_LOD = 0; c_fade = 0; }
    // A pass begins with the most, which what is drawn without a word of its own keeps (the cluster hierarchy, whose draws
    // hold many models): an edge is split by its length on the screen in any case, and a limit of none drops the triangle.
    void set_LOD(R_constant* C);
    void set_LOD(float LOD);
    // How many parts the edges of a model are split into at the level of detail, 1 at the least.
    static float parts(float lod);
    void set_fade(R_constant* C) { c_fade = C; set_fade(1.f); }
    // inverted: the complementary pixels (the level of detail fading in over the one fading out, da_autolod.h).
    void set_fade(float cover, bool inverted = false);

    CBackend& cmd_list;
};
} // namespace xray::render

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrCore/Tuning.h"

// Declared before the render namespace opens, or the externs would name
// xray::render::*::symbols that nothing defines. Both live in the engine (xr_ioc_cmd.cpp).
// The resolution read here is the one the targets were ACTUALLY created at, published by
// r2_rendertarget.cpp - r__water_ripple itself is a live console var, and taking it here would
// have the solver transform a texel count the targets do not have.
extern int ps_r__water_ripple_active;
extern int ps_r__rain_quality;

namespace xray::render
{
// The two compute passes of the solver, as blenders: a compute shader is bound to its input
// texture by NAME at compile time, so the FFT pass exists twice - element 0 reads scratch a,
// element 1 reads scratch b - and the transform's size is a compile-time constant of the
// shader (the group-shared line), so the pass is compiled once per resolution the preset
// ladder can ask for.
class CBlender_da_ripple_fft : public IBlender
{
public:
    u32 size{512};
    LPCSTR getComment() override { return "INTERNAL: the ripple field's FFT pass"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 1)
            return;
        C.r_ComputePass(size >= 1024 ? "da_ripple_fft_1024" : (size >= 512 ? "da_ripple_fft_512" : "da_ripple_fft_256"));
        C.r_Texture("s_fft_in", C.iElement ? r2_RT_water_ripple_fft "b" : r2_RT_water_ripple_fft "a");
        C.r_End();
    }
};

class CBlender_da_ripple_prop : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the ripple field's Fourier-space step"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_ripple_propagate");
        C.r_Texture("s_fft_in", r2_RT_water_ripple_fft "a");
        C.r_End();
    }
};

// One frame's ripple solve as the CPU prepared it.
struct DaRippleStep
{
    int steps{}; // fixed steps this frame
    u32 texels{}; // across the window
    float win{}; // metres across the window
    float texel_m{};
    float shift_u{}, shift_v{}; // the window's move since the last step, in uv (first step only)
    float rain_p{}, rain_amp{}; // a texel's chance of a drop per step, and the crater's depth
    float depth{}; // the water body's mean depth
    float speed{}, edge{}; // the ring clock's speed and the absorbing rim, from the environment
};

struct WaterRings
{
    float rate{}; // steps a second
    int most_steps{}; // a frame
    // A field nobody fed for so long has run out through the window's rim and is cleared.
    float settled_after{};
    float least_depth{}; // of the water body
    // Losses. In the solver, per wavelength: a wavelength-blind trickle that keeps a ring for
    // half a minute, and a viscosity that takes the short waves first - a few times water's
    // own, because a pond's surface film damps by k^2 as well. Dry ground is a rain puddle:
    // centimetres deep over a bed that takes the energy out in a second.
    float loss{}, viscosity{}, puddle_keeps{};
    float impact_time{}; // an impact's depth is spread over

    void Read(const Tuning::Section& in)
    {
        in(rate, "rate", 1.f);
        in(most_steps, "most_steps", 1);
        in(settled_after, "settled_after");
        in(least_depth, "least_depth", 0.001f);
        in(loss, "loss");
        in(viscosity, "viscosity");
        in(puddle_keeps, "puddle_keeps");
        in(impact_time, "impact_time");
    }
    float step() const { return 1.f / rate; }
};
static const Tuning::Table<WaterRings> g_water_rings{"engine_water_rings"};

// The drops of a rain that leave a ring of their own.
struct RainRings
{
    float least_rain{}; // mm/h
    float least_drop{}, fall_speed{}; // mm, m/s
    float crater{}; // metres
    float most_chance{}; // of a texel a step

    void Read(const Tuning::Section& in)
    {
        in(least_rain, "least_rain", 0.001f);
        in(least_drop, "least_drop");
        in(fall_speed, "fall_speed");
        in(crater, "crater");
        in(most_chance, "most_chance", 0.001f);
    }
};
static const Tuning::Table<RainRings> g_rain_rings{"engine_water_rings_rain"};

// The sim's own state. File scope like the cloud map's window centre: it belongs to this pass
// and to nothing else, and it is five values.
static float g_ripple_acc = 0.f; // fixed-step accumulator
static u32 g_ripple_step = 0; // steps since the level loaded; the rain hash's clock
static float g_ripple_prev_x = 0.f; // the window centre the field currently holds
static float g_ripple_prev_z = 0.f;
static gvk::Texture2D* g_ripple_primed = nullptr; // the surface that holds the state
// A field nothing was fed into since its clear is flat, and a step of a flat field is that flat field: no step is taken
// until a source runs.
static bool g_ripple_flat = true;
static float g_ripple_quiet = 0.f; // seconds since a source last ran

// Everything above belongs to ONE level. The targets are not recreated between levels, so the
// prime test below - keyed on the surface, which does not change - would never fire again and
// level 2 would start with level 1's heights still ringing in it. That is this repo's
// second-load bug class, and file-scope sim state is exactly how it happens.
//
// Called from da_water_field_update() (r4_water_field.cpp), which is the one place in the
// renderer that notices the bake was replaced.
void da_water_ripple_reset()
{
    g_ripple_acc = 0.f;
    g_ripple_step = 0;
    g_ripple_prev_x = 0.f;
    g_ripple_prev_z = 0.f;
    g_ripple_primed = nullptr;
    g_ripple_flat = true;
    g_ripple_quiet = 0.f;
}

// One compute pass of the solver: the element's shader and input, the given scratch as its
// output.
static void da_ripple_compute(CBackend& cmd_list, ref_selement& element, gvk::UnorderedAccessView* out, u32 groups_x,
    u32 groups_y, const std::function<void()>& constants)
{
    cmd_list.set_Element(element);
    constants();
    u32 initial = 1;
    auto* ctx = HW.get_context(cmd_list.context_id);
    ctx->CSSetUnorderedAccessViews(0, 1, &out, &initial);
    cmd_list.Compute(groups_x, groups_y, 1);
    gvk::UnorderedAccessView* none = nullptr;
    ctx->CSSetUnorderedAccessViews(0, 1, &none, &initial);
}

// Surface tension over density, m^3/s^2: what makes a 6 cm ripple faster than a 15 cm one.
static constexpr float ripple_tension = 7.28e-5f;

// Whether the field runs at all this frame: the tier, its targets and a window.
static bool da_ripple_active(const CRenderTarget& target)
{
    if (ps_r__water_ripple_active <= 0 || !target.rt_WaterRipple || !target.rt_WaterRippleFFT[0] ||
        !target.rt_WaterRippleFFT[1])
        return false;
    // Not gated on the level having a water body: a rain puddle is water too, and its rings
    // live in this field. A level with no bake is one sheet of open water.
    // Metres across the window, 0 when the tier is off.
    return env::frame().water.ripple_window.z > 0.f;
}

// Whether anything feeds the field this frame (da_water_ripple.h, "Sources"): an impact, a wader, rain into it.
static bool da_ripple_fed()
{
    const env::EnvironmentFrame& now = env::frame();
    return now.water.hits || now.water.wakes || (ps_r__rain_quality >= 4 && now.precipitation.rain_mmh > g_rain_rings->least_rain);
}

// Created on first use rather than in the render target's constructor, the way rt_ui is:
// the constructor is shared ground and this pass is the only thing that wants the shaders.
static void da_ripple_spectral_create(ref_shader& fft, ref_shader& prop, u32 texels)
{
    if (!fft)
    {
        static CBlender_da_ripple_fft b_fft;
        b_fft.size = texels;
        string64 name;
        xr_sprintf(name, "r2" DELIMITER "da_ripple_fft_%u", texels);
        fft.create(&b_fft, name);
    }
    if (!prop)
    {
        static CBlender_da_ripple_prop b_prop;
        prop.create(&b_prop, "r2" DELIMITER "da_ripple_propagate");
    }
}

// The CPU half of a frame's solve: the priming clears, the fixed-step accumulator, the sources and
// the window's shift. false = no step this frame.
//
// What lives here is everything that must not be decided per frame:
//
//   * the STEP is fixed and fed by an accumulator. A step tied to the frame time makes the
//     ripple speed track the frame rate, which is the single most common way this feature is
//     built wrong. The spectral step is exact for any dt - there is no Courant number - so it
//     runs at 30 Hz, which halves what the transforms cost and changes nothing a ring does;
//   * every wavelength moves at its own speed, from the full dispersion relation of water at
//     the body's mean depth. The first version of this field was a leapfrog stencil at one
//     speed, chosen for a pretty Courant number; the second tied that speed to the texel and
//     the third split it into three bands - and each of them drew a ring as one crest or three
//     moving as a block, where a pond draws a train whose long waves run ahead of its short
//     ones. A stencil has one speed; a spectrum has one per wave.
static bool da_ripple_prepare(CRenderTarget& target, DaRippleStep& step)
{
    const env::WaterFrame& water = env::frame().water;
    step.win = water.ripple_window.z;
    step.texels = u32(ps_r__water_ripple_active);
    step.texel_m = step.win / float(step.texels);

    // A fresh target holds whatever the allocator left in it: one garbage texel reading as a
    // NaN spreads over the whole field in one transform. Keyed on the surface the state
    // currently owns rather than on a flag, because a device reset rebuilds the targets and a
    // flag would not notice.
    if (g_ripple_primed != target.rt_WaterRipple->pSurface)
    {
        RCache.ClearRT(target.rt_WaterRipple, {});
        RCache.ClearRT(target.rt_WaterRippleFFT[0], {});
        RCache.ClearRT(target.rt_WaterRippleFFT[1], {});
        g_ripple_primed = target.rt_WaterRipple->pSurface;
        g_ripple_prev_x = water.ripple_window.x;
        g_ripple_prev_z = water.ripple_window.y;
        g_ripple_acc = 0.f;
        g_ripple_flat = true;
    }
    if (da_ripple_fed())
    {
        g_ripple_flat = false;
        g_ripple_quiet = 0.f;
    }
    else if (!g_ripple_flat && (g_ripple_quiet += Device.fTimeDelta) >= g_water_rings->settled_after)
    {
        RCache.ClearRT(target.rt_WaterRipple, {});
        RCache.ClearRT(target.rt_WaterRippleFFT[0], {});
        RCache.ClearRT(target.rt_WaterRippleFFT[1], {});
        g_ripple_flat = true;
    }
    if (g_ripple_flat)
    {
        // The flat field is the same field under any window.
        g_ripple_prev_x = water.ripple_window.x;
        g_ripple_prev_z = water.ripple_window.y;
        g_ripple_acc = 0.f;
        return false;
    }

    g_ripple_acc += Device.fTimeDelta;
    const WaterRings& rings = *g_water_rings;
    const float ripple_dt = rings.step();
    int steps = int(g_ripple_acc / ripple_dt);
    if (steps >= rings.most_steps)
    {
        // Past this backlog the frame is already stuttering and
        // simulating the arrears only makes the next one later still, so the debt is written
        // off instead of carried - the field slows down for a moment, which nobody can see.
        steps = rings.most_steps;
        g_ripple_acc = 0.f;
    }
    else
        g_ripple_acc -= float(steps) * ripple_dt;
    if (steps <= 0)
        return false;
    step.steps = steps;

    // The water body's mean depth, from the bake. Waves longer than a few times it slow down
    // and lose their dispersion, which is why a marsh pool carries no swell at all.
    step.depth = std::max(water.body.x, rings.least_depth);
    step.speed = water.ripple_speed;
    step.edge = env::WaterFrame::ripple_edge;

    // Rain into the field is the top tier's line in the ladder, and rain_quality is the knob
    // that carries "Extreme" without a second one having to agree with it.
    step.rain_p = 0.f;
    step.rain_amp = 0.f;
    if (ps_r__rain_quality >= 4)
    {
        const float R = env::frame().precipitation.rain_mmh;
        const RainRings& drops = *g_rain_rings;
        if (R > drops.least_rain)
        {
            // Marshall-Palmer: N(D) = N0*exp(-lambda*D) with N0 = 8000 /m3/mm and lambda in
            // 1/mm, so the drop count is N0/lambda and the flux is that times the fall speed.
            // Counted over the larger drops alone on purpose: a texel here is 3-12 cm and the crater of a
            // 1 mm drop is half a centimetre, so the small stuff cannot be resolved as a ring
            // at all and stays where it already is - the rain-ripple normal map in
            // settings_da_water.h. What is left is the drops that genuinely leave a ring.
            const float lambda = 4.1f * powf(R, -0.21f);
            const float flux = (8000.f / lambda) * drops.fall_speed * expf(-lambda * drops.least_drop); // drops/m2/s
            step.rain_p = flux * step.texel_m * step.texel_m * ripple_dt;
            step.rain_amp = drops.crater;
            // Past that chance per texel per step the drops stop being separable, so
            // the surplus goes into the depth of each crater instead of into more of them.
            if (step.rain_p > drops.most_chance)
            {
                step.rain_amp *= step.rain_p / drops.most_chance;
                step.rain_p = drops.most_chance;
            }
        }
    }

    // The window is solved once per frame, so it only moves on the first step of one. Both
    // centres are snapped to whole texels, which is what makes this a copy of the field
    // rather than a resample of it - resampling every frame smears it into mush.
    step.shift_u = (water.ripple_window.x - g_ripple_prev_x) / step.win;
    step.shift_v = (water.ripple_window.y - g_ripple_prev_z) / step.win;
    // The window the field holds once these steps ran. Only when a step runs: otherwise the
    // field still holds the OLD window, and moving the recorded centre without resampling would
    // shift the whole thing sideways.
    g_ripple_prev_x = water.ripple_window.x;
    g_ripple_prev_z = water.ripple_window.y;
    return true;
}

// One or more fixed steps of the interaction ripple field. The real-space
// half - the window shift, the losses at the rim and on dry ground, the sources - is
// da_water_ripple.ps; the wave motion is solved in Fourier space by da_ripple_propagate.cs
// between two FFTs (da_ripple_fft.h): Tessendorf's eWave. The readers bind one fixed name: the
// solver's last pass lands in scratch b, whose image then becomes "$user$water_ripple0"'s.
void CRenderTarget::phase_water_ripple()
{
    if (!da_ripple_active(*this))
        return;
    if (!s_water_ripple)
        s_water_ripple.create("da_water_ripple");
    da_ripple_spectral_create(s_water_ripple_fft, s_water_ripple_prop, u32(ps_r__water_ripple_active));
    if (!s_water_ripple || !s_water_ripple_fft || !s_water_ripple_prop)
        return;

    GPU_MARK(DA_phase_water_ripple);

    DaRippleStep step;
    if (!da_ripple_prepare(*this, step))
        return;
    for (int s = 0; s < step.steps; ++s)
        phase_water_ripple_step(RCache, step, s);

    // Back to the device-sized viewport and target for whatever renders next.
    u_setrt_scene_base(RCache);
}

void CRenderTarget::phase_water_ripple_step(CBackend& cmd_list, const DaRippleStep& step, int index)
{
    const u32 texels = step.texels;
    const float shift_u = index == 0 ? step.shift_u : 0.f;
    const float shift_v = index == 0 ? step.shift_v : 0.f;
    // ---- real space: shift, losses, sources, into scratch a ----------------------------------
    u_setrt(cmd_list, rt_WaterRippleFFT[0], nullptr, nullptr, (gvk::DepthStencilView*)nullptr);
    // u_setrt binds the target but leaves the viewport alone, and the field is not screen
    // sized: without this the quad rasterizes at screen size and only a corner of it lands.
    cmd_list.SetViewport({ 0.f, 0.f, float(rt_WaterRipple->dwWidth), float(rt_WaterRipple->dwHeight), 0.f, 1.f });
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_Z(FALSE);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_ColorWriteEnable();

    // FVF::TL and the same quad as our other fullscreen passes: a vertex layout that does
    // not match the vertex shader is dropped without a single message.
    u32 Offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    cmd_list.set_Element(s_water_ripple->E[0]);
    cmd_list.set_Geometry(g_combine);
    // Every source in the sim is a depth in metres; sim2.yz say how many steps that depth is
    // spread over. Feeding it once per step instead drives the field into its clamp. sim2.w is
    // the clock the slots' ring radius runs on.
    cmd_list.set_c("da_ripple_sim", g_water_rings->puddle_keeps, 0.f, float(texels), float(g_ripple_step));
    cmd_list.set_c("da_ripple_src", shift_u, shift_v, step.rain_p, step.rain_amp);
    cmd_list.set_c("da_ripple_sim2", g_water_rings->step(), g_water_rings->impact_time, 0.15f, step.speed);
    cmd_list.set_c("da_ripple_sim3", step.edge, step.texel_m, 0.f, 0.f);
    cmd_list.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);

    // The pass ends here: the scratch just drawn into is the compute passes' input and, two passes on, their output.
    cmd_list.set_RT(nullptr, 0);
    cmd_list.set_RT(nullptr, 1);
    cmd_list.set_RT(nullptr, 2);
    cmd_list.set_RT(nullptr, 3);

    // ---- Fourier space: a -> b -> a (forward), step, b -> a -> b (inverse) ----------------
    const u32 groups_prop = (texels + 15) / 16;
    const float scale_inv = 1.f / float(texels);
    const float k_per_index = PI_MUL_2 / step.win;
    const auto fft = [&](u32 element, gvk::UnorderedAccessView* out, float axis, float inverse, float scale) {
        da_ripple_compute(cmd_list, s_water_ripple_fft->E[element], out, texels, 1,
            [&] { cmd_list.set_c("da_fft_ctl", axis, inverse, scale, 0.f); });
    };
    fft(0, rt_WaterRippleFFT[1]->pUAView, 0.f, 0.f, 1.f);
    fft(1, rt_WaterRippleFFT[0]->pUAView, 1.f, 0.f, 1.f);
    da_ripple_compute(cmd_list, s_water_ripple_prop->E[0], rt_WaterRippleFFT[1]->pUAView, groups_prop,
        groups_prop, [&] {
            cmd_list.set_c("da_ripple_disp", k_per_index, step.depth, g_water_rings->step(), float(texels));
            cmd_list.set_c("da_ripple_disp2", ripple_tension, g_water_rings->viscosity, g_water_rings->loss, 0.f);
        });
    fft(1, rt_WaterRippleFFT[0]->pUAView, 0.f, 1.f, scale_inv);
    fft(0, rt_WaterRippleFFT[1]->pUAView, 1.f, 1.f, scale_inv);

    // Hand the finished step to whoever reads it next - the following step, or the surface
    // shader this frame - under the one name every reader binds.
    rt_WaterRipple->swap_surface(cmd_list, *rt_WaterRippleFFT[1]);
    g_ripple_primed = rt_WaterRipple->pSurface;
    ++g_ripple_step;
}

// What the field holds, read back through a staging copy and logged: the extent, the largest
// height and velocity and the height's rms over the three surfaces. r__water_ripple_stats, for
// the QA rig - a screenshot cannot say whether a texture is empty or merely too faint to see.
static void da_water_ripple_stats_one(pcstr name, const ref_rt& rt, pcstr dump = nullptr)
{
    if (!rt || !rt->pSurface)
    {
        Msg("* [ripple] %s: no target", name);
        return;
    }
    gvk::Texture2DDesc desc;
    rt->pSurface->GetDesc(&desc);
    desc.Usage = gvk::USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    gvk::Texture2D* staging = nullptr;
    if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &staging)) || !staging)
    {
        Msg("* [ripple] %s: no staging copy", name);
        return;
    }
    auto* ctx = HW.get_context(RCache.context_id);
    ctx->CopyResource(staging, rt->pSurface);
    gvk::MappedSubresource mapped;
    if (gvk::Succeeded(ctx->Map(staging, 0, gvk::MAP_READ, 0, &mapped)))
    {
        double sum2 = 0.0;
        float max_h = 0.f, max_v = 0.f;
        u32 nonzero = 0, nans = 0;
        for (u32 y = 0; y < desc.Height; ++y)
        {
            const float* row = reinterpret_cast<const float*>(static_cast<const u8*>(mapped.pData) + y * mapped.RowPitch);
            for (u32 x = 0; x < desc.Width; ++x)
            {
                const float h = row[x * 2], v = row[x * 2 + 1];
                if (h != h || v != v)
                {
                    ++nans;
                    continue;
                }
                if (h != 0.f || v != 0.f)
                    ++nonzero;
                sum2 += double(h) * double(h);
                max_h = std::max(max_h, _abs(h));
                max_v = std::max(max_v, _abs(v));
            }
        }
        // The height as a picture, for the rig: 128 is flat, two centimetres either way is the
        // full range. A number cannot say whether a field is rings or a smear.
        if (dump)
        {
            string_path path;
            FS.update_path(path, "$app_data_root$", dump);
            if (IWriter* W = FS.w_open(path))
            {
                string64 head;
                xr_sprintf(head, "P5\n%u %u\n255\n", desc.Width, desc.Height);
                W->w(head, u32(xr_strlen(head)));
                xr_vector<u8> line(desc.Width);
                for (u32 y = 0; y < desc.Height; ++y)
                {
                    const float* row = reinterpret_cast<const float*>(static_cast<const u8*>(mapped.pData) + y * mapped.RowPitch);
                    for (u32 x = 0; x < desc.Width; ++x)
                        line[x] = u8(clampr(128.f + row[x * 2] * (127.f / 0.02f), 0.f, 255.f));
                    W->w(line.data(), desc.Width);
                }
                FS.w_close(W);
            }
        }
        ctx->Unmap(staging, 0);
        Msg("* [ripple] %s: %ux%u, %u nonzero, %u nan, max |h| %.4f m, max |v| %.3f m/s, rms h %.5f", name, desc.Width,
            desc.Height, nonzero, nans, max_h, max_v, float(sqrt(sum2 / double(desc.Width * desc.Height))));
    }
    else
        Msg("* [ripple] %s: map failed", name);
    _RELEASE(staging);
}

void da_water_ripple_stats()
{
    if (!frame_target())
        return;
    Msg("* [ripple] active %d texels, step %u, accumulator %.3f", ps_r__water_ripple_active, g_ripple_step, g_ripple_acc);
    string64 dump;
    xr_sprintf(dump, "water_ripple_%u.pgm", g_ripple_step);
    da_water_ripple_stats_one("state", frame_target()->rt_WaterRipple, dump);
    da_water_ripple_stats_one("scratch a", frame_target()->rt_WaterRippleFFT[0]);
    da_water_ripple_stats_one("scratch b", frame_target()->rt_WaterRippleFFT[1]);
}
} // namespace xray::render

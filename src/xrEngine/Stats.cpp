#include "stdafx.h"
#include "GameFont.h"
#pragma hdrstop

#include "xrCDB/ISpatial.h"
#include "IGame_Persistent.h"
#include "IGame_Level.h"
#include "Render.h"
#include "xr_object.h"

#include "xr_input.h"
#include "PerformanceAlert.hpp"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrPhoto/Look.h"

namespace
{
struct FrameCounter
{
    shared_str font;
    u32 colour;
    float edge;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        TunedColour(in, colour, "colour");
        in(edge, "edge");
    }
};
const Tuning::Table<FrameCounter> g_frame_counter{"engine_frame_counter"};

struct FrameGraph
{
    int right, top, width, height;
    u32 frame_colour, ground_colour, full_colour, middle_colour;
    float full, middle, highest;
    u32 kept;

    void Read(const Tuning::Section& in)
    {
        in(right, "right");
        in(top, "top");
        in(width, "width", 1);
        in(height, "height", 1);
        TunedColour(in, frame_colour, "frame_colour");
        TunedColour(in, ground_colour, "ground_colour");
        TunedColour(in, full_colour, "full_colour");
        TunedColour(in, middle_colour, "middle_colour");
        in(full, "full");
        in(middle, "middle");
        in(highest, "highest", EPS);
        in(kept, "kept", 2);
    }
};
const Tuning::Table<FrameGraph> g_frame_graph{"engine_frame_graph"};
} // namespace

int g_ErrorLineCount = 15;
Flags32 g_stats_flags = {};

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
bool g_bDisableRedText = false;
int g_bShowRedText = 1;
CStats::CStats()
{
    statsFont = nullptr;
    fpsFont = nullptr;
    Device.overlays.Add(this, CRenderDevice::OverlayStatistics);
}

CStats::~CStats()
{
    Device.overlays.Remove(this);
    xr_delete(statsFont);
}

static void DumpTaskManagerStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    const size_t executed = TaskScheduler->GetExecutedCount();
    static size_t executedBefore{};

    font.OutNext("Task scheduler:    ");
    font.OutNext("- threads:       %zu", TaskScheduler->GetWorkersCount());
    font.OutNext("- tasks:         %zu", executed);
    font.OutNext("  - this frame:  %zu", executed - executedBefore);
    executedBefore = executed;
}

static void DumpSpatialStatistics(IGameFont& font, const SpatialIndex& index)
{
    const SpatialIndex::Counts counts = index.counts();
    font.OutNext("%s:", index.name());
    font.OutNext("- things/blocks: %u/%u", counts.things, counts.blocks);
    font.OutNext("- laid out:      %u times", counts.layouts);
}

static void DumpSoundStatistics(IGameFont& font)
{
    CSound_stats stats;
    GEnv.Sound->statistic(&stats, nullptr);
    font.OutNext("*** SOUND:    %2.2fms, up to %2.2fms", stats._update, stats._update_longest);
    font.OutNext("Playing:      %u", stats._simulated);
    font.OutNext("Voices:       %u, %u fade out", stats._rendered, stats._leaving);
    font.OutNext("Streams:      %u, dry %u", stats._streams, stats._dry);
    font.OutNext("Cut:          %u", stats._cut);
    font.OutNext("Ways, rays:   %u, %u", stats._looks, stats._rays);
    font.OutNext("Events:       %u", stats._events);
    font.OutNext("Decoded:      %u, %u MB", stats._decoded, u32(stats._decoded_bytes >> 20));
    font.OutNext("    HIT/MISS: %u/%u", stats._hits, stats._misses);
    font.OutNext("MIXER:        %2.2fms, up to %2.2fms", stats._mixer, stats._mixer_longest);
    font.OutNext("HELD BACK:    %2.1f dB", stats._held_back);
    for (const CSound_stats::Bus& bus : stats._buses)
        if (bus.name && bus.loudness > g_statistics->quiet)
            font.OutNext("%12s: %3.1f LUFS, %2.1f dB", bus.name, bus.loudness, bus.ducked);
    for (const CSound_stats::State& state : stats._states)
        if (state.name && state.share > 0.f)
            font.OutNext("%12s: %3.0f%%", state.name, state.share * 100.f);
}

void CStats::Show()
{
    // The frame is a photograph.
    if (photo::g_look.fine)
        return;
    auto& font = *statsFont;
    PerformanceAlert alertInstance(font.GetHeight(), g_statistics->alert_at);
    auto alertPtr = g_bDisableRedText ? nullptr : &alertInstance;

    // Show them
    if (psDeviceFlags.test(rsStatistic))
    {
        font.SetColor(0xFFFFFFFF);
        font.OutSet(0, 0);
        Device.DumpStatistics(font, alertPtr);
        if (g_pGameLevel)
            g_pGameLevel->DumpStatistics(font, alertPtr);
        Engine.Sheduler.DumpStatistics(font, alertPtr);
        DumpTaskManagerStatistics(font, alertPtr);
        if (g_pGamePersistent)
        {
            g_pGamePersistent->DumpStatistics(font, alertPtr);
            DumpSpatialStatistics(font, g_pGamePersistent->SpatialSpace);
        }
        font.OutSet(g_statistics->renderer_at, 0);
        GEnv.Render->DumpStatistics(font, alertPtr);
        font.OutSkip();
        DumpSoundStatistics(font);
        font.OutSkip();
        pInput->DumpStatistics(font, alertPtr);
        font.OutSkip();
    }
    if (psDeviceFlags.test(rsCameraPos))
    {
        float refHeight = font.GetHeight();
        font.SetHeightI(g_statistics->camera_letters);
        font.SetColor(0xffffffff);
        font.Out(g_statistics->camera_at.x, g_statistics->camera_at.y, "CAMERA POSITION:  [%3.2f,%3.2f,%3.2f]", VPUSH(Device.vCameraPosition));
        font.SetHeight(refHeight);
    }
    font.OnRender();

    if (psDeviceFlags.test(rsShowFPS))
    {
        const auto fps = u32(Device.GetStats().fFPS);
        const float edge = Device.dwHeight * g_frame_counter->edge;
        fpsFont->Out(Device.dwWidth - edge, edge, "%u", fps);
        fpsFont->OnRender();
    }
    if (psDeviceFlags.test(rsShowFPSGraph))
    {
        const auto fps = Device.GetStats().fFPS;
        const auto fpsMidThr = g_frame_graph->middle;
        const auto fpsMaxThr = g_frame_graph->full;
        fpsGraph->AppendItem(fps, color_xrgb(
            fps <  fpsMaxThr ? 255 : 0,
            fps >= fpsMidThr ? 255 : 0,
            0));
        fpsGraph->OnRender();
    }
}

void CStats::OnDeviceCreate()
{
    g_bDisableRedText = !!strstr(Core.Params, "-xclsx");

    statsFont = xr_new<CGameFont>(g_statistics->font.c_str(), CGameFont::fsDeviceIndependent);
    fpsFont = xr_new<CGameFont>(g_frame_counter->font.c_str(), CGameFont::fsDeviceIndependent);
    fpsFont->SetAligment(CGameFont::alRight);
    fpsFont->SetColor(g_frame_counter->colour);

    fpsGraph = xr_make_unique<CStatGraph>(false);
    fpsGraph->SetStyle(CStatGraph::EStyle::stBarLine);
    const int width = int(Device.dwWidth), height = int(Device.dwHeight);
    const FrameGraph& graph = *g_frame_graph;
    fpsGraph->SetRect(width - height * graph.right / 1080, height * graph.top / 1080 - height, height * graph.width / 1080,
        height * graph.height / 1080, graph.frame_colour, graph.ground_colour);
    fpsGraph->AddMarker(CStatGraph::EStyle::stHor, graph.full, graph.full_colour);
    fpsGraph->AddMarker(CStatGraph::EStyle::stHor, graph.middle, graph.middle_colour);
    fpsGraph->SetMinMax(0.0f, graph.highest, graph.kept);
}

void CStats::OnDeviceDestroy()
{
    SetLogCB(nullptr);
    xr_delete(statsFont);
    xr_delete(fpsFont);
    if (fpsGraph)
        fpsGraph->OnDeviceDestroy();
    fpsGraph = nullptr;
}

void CStats::OnRender()
{
// XXX: move to xrSound
}

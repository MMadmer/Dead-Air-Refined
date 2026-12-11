// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The [texload] numbers: how long texture loads take, in the upload pool's batches, while a level loads and
// once it is in play; and the texture helpers texture_load shares (Texture.cpp).
#pragma once

namespace xray::render::RENDER_NAMESPACE
{
// r__texload_stats: the last batches and this level's synchronous loads.
void da_texload_log_stats();

// One texture_load: its wall time and the CPU spent reading (archive open, LZO inflate), parsing,
// creating the resource and in the codec. `error`: no texture came out.
struct DaTexloadSample
{
    float total_ms{};
    float read_ms{};
    float create_ms{};
    float codec_ms{};
    u64 bytes{};
    bool error{};
};

// A timestamp for the sample fields (QueryPerformanceCounter ticks) and the milliseconds since one.
u64 da_texload_ticks();
float da_texload_ms_since(u64 ticks);

void da_texload_note(const DaTexloadSample& sample);

// The texture upload pool (ResourceManager.cpp): every worker thread marks itself once; a batch is begun
// by Start, ended by its last worker and reported (one line) by the first thread that joins it.
void da_texload_batch_worker();
// The calling thread streams textures beside the frames: its loads are no game load the statistics count.
void da_texload_stream_worker();
void da_texload_batch_begin(pcstr label, size_t textures, size_t workers);
void da_texload_batch_end();
void da_texload_batch_joined(float wait_ms);

// A level's synchronous loads (outside the pool), split into its load (until the level is ready and its
// precache frames are over) and its play: begin = its final upload (upload_ms = how long that call took),
// end = its unload or the next level load, which prints both groups once.
void da_texload_game_begin(float upload_ms);
void da_texload_game_end();

// Times CRender::LoadBuffers ([texload] geometry line).
class DaGeometryTimer
{
public:
    explicit DaGeometryTimer(bool alternative);
    ~DaGeometryTimer();
    DaGeometryTimer(const DaGeometryTimer&) = delete;
    DaGeometryTimer& operator=(const DaGeometryTimer&) = delete;

private:
    u64 m_start;
    bool m_alternative;
};

// ---- shared with texture_load (Texture.cpp) ---------------------------------------------------------
// The file texture_load opens for `name` (level, saves, game textures, bump fallbacks); false = none.
// `quiet`: false instead of a logged fallback (default bump map, the "not existing" texture).
bool texture_resolve_name(pcstr name, string_path& fn, bool quiet = false);
// The file of `name` in `folder` in either container, DDS or KTX2: of two, the one the file system mounted last,
// so a module's or a loose DDS replaces an archive's KTX2 as a file of the same name would (IMAGES.md, section 6).
FileStatus texture_file(string_path& fn, pcstr folder, pcstr name);
// CTexture objects alive now (the leak check of a level change, r__texload_stats).
u32 da_texload_live_textures();
int get_texture_load_lod(LPCSTR fn);
u32 calc_texture_size(int lod, u32 mip_cnt, size_t orig_size);
} // namespace xray::render::RENDER_NAMESPACE

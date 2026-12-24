// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The [texload] numbers: how long texture loads take, in the batches, while a level loads and
// once it is in play; and the texture helpers texture_load shares (Texture.cpp).
#pragma once

namespace Assets
{
struct Ticket;
}

namespace xray::render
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

// What the calling thread loads textures for: a frame that stands meanwhile, a batch of a level's load, or the stream beside
// the frames, whose loads the statistics leave out.
enum class DaTexloadOf : u8
{
    Frame,
    Batch,
    Stream,
};
class DaTexloadScope
{
public:
    explicit DaTexloadScope(DaTexloadOf of);
    ~DaTexloadScope();
    DaTexloadScope(const DaTexloadScope&) = delete;
    DaTexloadScope& operator=(const DaTexloadScope&) = delete;

private:
    DaTexloadOf m_before;
};
// A batch (da_texture_stream_batch) is reported, one line, when it is joined.
void da_texload_batch_begin(pcstr label, size_t textures);
void da_texload_batch_joined(float wait_ms);

// A level's synchronous loads (outside the batches), split into its load (until the level is ready and its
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
// Has the bytes read ahead that this work of the lane, a load of the texture from the mip whose larger side fits `top` (0: the
// whole chain), will copy.
void texture_read_ahead(Assets::Ticket work, const shared_str& name, u32 top);
// The file of `name` in `folder` in either container, DDS or KTX2: of two, the one the file system mounted last,
// so a module's or a loose DDS replaces an archive's KTX2 as a file of the same name would (IMAGES.md, section 6).
FileStatus texture_file(string_path& fn, pcstr folder, pcstr name);
// CTexture objects alive now (the leak check of a level change, r__texload_stats).
u32 da_texload_live_textures();
int get_texture_load_lod(LPCSTR fn);
u32 calc_texture_size(int lod, u32 mip_cnt, size_t orig_size);
} // namespace xray::render

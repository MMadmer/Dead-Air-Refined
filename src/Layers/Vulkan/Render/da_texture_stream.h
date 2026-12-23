// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Mip streaming of the textures a level names (docs/dead-air/vulkan-native/VULKAN_RENDERER.md, "Texture streaming"):
// a texture loads its tail - the mips whose larger side is at most da_texture_tail_top - and, once a pass binds it, the
// chain from the mip its nearest draw needs (its object's size on the screen), loaded on worker threads and swapped in
// between frames. A level no draw needs for a while steps down, a chain no pass binds for long gives way to the tail.
// The ray tracing reads what is bound and asks for nothing: a texture only the rays see keeps its tail.
#pragma once

namespace xray::render
{
class CTexture;
struct ShaderElement;

// The largest side of a resident tail, in texels.
constexpr u32 da_texture_tail_top = 128;

// What CRender::texture_load is asked for a streamed texture and what it answers.
struct DaTextureTail
{
    // In: the largest side the tail may have; 0 loads the whole chain.
    u32 top = 0;
    // In: a file without mips larger than the tail may answer with a placeholder - one texel (one block) of its
    // average colour and no alpha - which `whole_only` then says: the file has no levels between it and the whole.
    bool placeholder = false;
    // Out: the texture holds its tail; width and height are its whole chain's top (after the quality's skip).
    bool tail = false;
    bool whole_only = false;
    u32 width = 0;
    u32 height = 0;
};

// Whether a texture of this name streams: a plain file texture of the world (not the interface's, a font, the sky,
// a lightmap, the terrain, the grass and tree billboards, the engine's own).
bool da_texture_streams(pcstr name);
// The scene's gathering (any thread): an object of `radius` at squared distance `dist_sq` drawn with `sh` this frame
// needs its textures' chains from the mip that gives it kTexelsPerPixel texels per pixel of its screen size.
void da_texture_stream_want(const ShaderElement& sh, float radius, float dist_sq);
// A pass bound t below the level its draws need (CTexture::Apply): that level is asked for, once until it comes.
void da_texture_stream_ask(CTexture* t);
// t's file is loaded on the workers and is the texture's between frames. The season moved t to another one
// (CResourceManager::SyncTextureSeason): its tail and the level that was bound come, and the old one is drawn meanwhile.
// Or t has none yet (CTexture::LoadAhead).
void da_texture_stream_file(CTexture* t);
// t unloads: its request or the load under way is forgotten.
void da_texture_stream_forget(CTexture* t);
// A consumer keeps t's view or surface (CTexture::Pin): its whole chain is loaded now and streams no more.
void da_texture_stream_pin(CTexture* t);
// The whole chain now, synchronously; the texture keeps streaming (CTexture::Ready).
void da_texture_stream_ready(CTexture* t);
// Between frames (CRender::OnFrame): the finished loads are swapped in, chains idle for long give way to their tails.
void da_texture_stream_frame();
// The end of a level's precache: every chain its frames asked for is loaded and swapped in before the screen shows.
void da_texture_stream_flush();
// The renderer goes: the workers stop, the loads under way are dropped.
void da_texture_stream_shutdown();
} // namespace xray::render

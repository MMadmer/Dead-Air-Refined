// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Mip streaming of the textures a level names (docs/dead-air/VULKAN_RENDERER.md, "Texture streaming"):
// a texture loads its tail - the mips whose larger side is at most da_texture_tail_top - and, once a pass binds it, the
// chain from the mip its nearest draw needs (its object's size on the screen), brought by the loaders
// (docs/dead-air/ASSETS.md) and swapped in between frames. A level no draw needs for a while steps down, a chain no pass binds for long gives way to the tail.
// The ray tracing reads what is bound and asks for nothing: a texture only the rays see keeps its tail.
#pragma once

#include "xrAssets/Lane.h"

namespace xray::render
{
class CTexture;
struct Shader;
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
// The preset's texels per pixel (da_texture_stream.cpp kTexelsPerPixel), from the next frame's draws.
void da_texture_stream_apply_preset(u32 preset);
// The scene's gathering (any thread): an object of `radius` at `place`, at squared distance `dist_sq`, drawn with `sh` this
// frame needs its textures' chains from the mip that gives it the preset's texels per pixel of its screen size. A camera
// that moves asks for the size at the nearest it comes while a level loads (CameraApproach), unless the memory is short.
void da_texture_stream_want(const ShaderElement& sh, float radius, const Fvector& place, float dist_sq);
// The same gathering, of every phase: whether each texture of the shader has its file. One that nobody asked for since its
// level ended is asked for here. What is `seen` in the picture asks for the missing ones first and at the size it needs; it
// is drawn from the frame they have come.
bool da_texture_stream_there(const Shader& shader, float radius, const Fvector& place, float dist_sq, bool seen);
// Whether a file of one of its textures is on its way, the first one or another season's.
bool da_texture_stream_comes(const Shader& shader);
// A texture lost its file: no shader is known to be whole any more.
void da_texture_stream_unloaded();
// How large an object of `radius` at squared distance `dist_sq` stands on the screen, in pixels: the need of whatever is
// missing there (Assets::Priority::Missing).
float da_screen_pixels(float radius, float dist_sq);
// The level t asks for (CTexture::stream_ask), above the one its draws are bound to, or the level its first file comes with.
void da_texture_stream_ask(CTexture* t, Assets::Priority priority = Assets::Priority::Visible);
// t's file comes over the loaders and is the texture's between frames. The season moved t to another one
// (CResourceManager::SyncTextureSeason): its tail and the level that was bound come, and the old one is drawn meanwhile.
// Or t has none yet (CTexture::LoadAhead).
void da_texture_stream_file(CTexture* t, Assets::Priority priority);
// The first files of a level's textures at once, before everything else.
void da_texture_stream_batch(const xr_vector<CTexture*>& textures, pcstr label);
// Between frames: all that was asked for is bound when it returns. The main thread loads its share meanwhile.
void da_texture_stream_join();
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
// The renderer goes, and what was asked for with it.
void da_texture_stream_shutdown();
} // namespace xray::render

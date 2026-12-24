// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain core (docs/dead-air/VOXEL_TERRAIN.md): the field, its edits, its meshes and levels of detail, its
// collision and its file. One library for the game and for every tool: a plain C interface, no dependency on the engine.
// A field is immutable and reference counted: an edit answers a new one that shares all it did not touch, so a worker
// reads its field without a lock and an undo step is the previous handle.
//
// Units: metres outside, voxels inside. Density: below zero is matter. Every call is safe on any thread unless it says
// "owner's thread".
#pragma once

#include <stdint.h>

#if !defined(_WIN32)
#define VOX_API extern "C" __attribute__((visibility("default")))
#elif defined(XRVOXEL_EXPORTS)
#define VOX_API extern "C" __declspec(dllexport)
#else
#define VOX_API extern "C" __declspec(dllimport)
#endif

// Raised with every addition. A caller built for a number works with every library that answers it or more: a function, a
// structure and what an operation makes of a field never change - another result is another kind (the tests hold the hash).
#define VOX_ABI 1u

#define VOX_CHUNK 32u          // cells along a chunk's side, at every level of detail
#define VOX_TILE 16u           // columns along a tile's side: what an edit makes the terrain's own
#define VOX_UNIT 128u          // the parts of a voxel: heights, densities and mesh positions
#define VOX_HEIGHT 512u        // the voxels a field may hold vertically
#define VOX_MAX_MATERIALS 32u
#define VOX_MAX_LEVELS 7u
#define VOX_NO_MATERIAL 255u

typedef struct vox_field vox_field;
typedef struct vox_stream vox_stream;
typedef struct vox_collider vox_collider;

typedef struct vox_desc
{
    float origin[3];  // the corner of the field: the lowest x, y and z
    float voxel;      // metres: 0.25, 0.5 or 1
    uint32_t size[2]; // columns along x and z, multiples of VOX_CHUNK
    uint32_t height;  // voxels along y, VOX_HEIGHT at most
} vox_desc;

// What a field's matter is made of. Strings are copied; null is an empty one.
typedef struct vox_material
{
    const char* name;
    const char* texture;       // the texture's name without its extension
    const char* game_material; // the material of the game: steps, hits, physics
    float tile;                // metres one repeat of the texture covers
    uint32_t under;            // the material below the surface layer, its own index for none
    uint32_t steep;            // the material a slope shows, its own index for none
    uint32_t flags;            // VOX_MATERIAL_*
} vox_material;
#define VOX_MATERIAL_GRASS 1u // grass may grow on it
#define VOX_MATERIAL_FIXED 2u // no edit of the running game removes it

typedef struct vox_box
{
    float lo[3], hi[3]; // empty while lo.x > hi.x
} vox_box;

// ---- the field --------------------------------------------------------------------------------------------------

VOX_API uint32_t vox_abi(void);
VOX_API const char* vox_error(void); // why this thread's last call that answered null or 0 did

// A flat field: its ground `level` metres above the origin, of material 0.
VOX_API vox_field* vox_create(const vox_desc* desc, const vox_material* materials, uint32_t count, float level);
VOX_API void vox_retain(const vox_field* field);
VOX_API void vox_release(const vox_field* field);
VOX_API void vox_get_desc(const vox_field* field, vox_desc* out);
VOX_API uint32_t vox_material_count(const vox_field* field);
VOX_API void vox_get_material(const vox_field* field, uint32_t index, vox_material* out); // strings live as the field does
// The same matter under another palette (the field's material indices keep their meaning).
VOX_API vox_field* vox_with_materials(const vox_field* field, const vox_material* materials, uint32_t count);
VOX_API uint64_t vox_hash(const vox_field* field);  // of the content
VOX_API uint64_t vox_bytes(const vox_field* field); // of the memory it holds (shared parts counted whole)
VOX_API void vox_bounds(const vox_field* field, vox_box* out); // of the surface

typedef struct vox_stats
{
    uint64_t bytes;
    uint32_t tiles, shared_tiles, bricks, edited_tiles;
} vox_stats;
VOX_API void vox_get_stats(const vox_field* field, vox_stats* out);

// ---- edits ------------------------------------------------------------------------------------------------------

enum vox_op_kind
{
    // The surface seen from above, inside a circle or a rotated rectangle; `edge` metres of fall-off inside it.
    VOX_RAISE = 0,    // by `value` metres (below zero lowers)
    VOX_LEVEL = 1,    // to the height `value` (world metres), by `strength`
    VOX_SMOOTH = 2,   // by `strength`
    VOX_NOISE = 3,    // `value` metres of fractal noise of wavelength `wave`, `seed`
    VOX_RAMP = 4,     // an even slope from `a` to `b`, `size[0]` metres wide to each side; a path: its own heights
    VOX_PAINT = 5,    // the surface's material, by `strength` against a noise for a frayed border; a rectangle with
                      // `data` takes shares of 0..1 from it as an imprint takes heights
    VOX_IMPRINT = 6,  // heights from `data` (world metres, rows along z) stretched over the rectangle
    // A body in space: a sphere of radius size[0] swept from `a` to `b`, or a rotated box of half sizes `size`.
    VOX_DIG = 16,
    VOX_FILL = 17,
    VOX_COAT = 18,    // the material of the matter inside the body
    VOX_SOFTEN = 19,  // the density inside the body, blurred by `strength`
};
enum vox_op_shape
{
    VOX_ROUND = 0, // a circle, a sphere or a capsule
    VOX_RECT = 1,  // a rectangle or a box
    VOX_PATH = 2,  // a line of any number of points, `size[0]` metres to each side: a stroke, a road, a tunnel
};
#define VOX_MAX_PATH 4096u
#define VOX_OP_RUNTIME 1u // an edit of the running game: fixed materials stay

typedef struct vox_op
{
    uint32_t kind, shape;
    float a[3], b[3];  // the middle; a sphere's and a ramp's ends
    float size[3];     // the radius in [0], or half sizes
    float heading;     // radians round y
    float edge;        // metres of fall-off
    float value;
    float strength;    // 0..1
    float wave;
    uint32_t seed;
    uint32_t material; // VOX_NO_MATERIAL keeps what is there (a fill then takes the surface's)
    uint32_t flags;
    const float* data; // VOX_IMPRINT: data_size[0] * data_size[1] heights; VOX_PATH: data_size[0] points of data_size[1] = 3
    uint32_t data_size[2];
} vox_op;

typedef struct vox_edit_info
{
    vox_box box;          // what changed
    float removed, added; // cubic metres
    float removed_of[VOX_MAX_MATERIALS];
} vox_edit_info;

// Answers a new field (the same one, retained, when nothing changed); null on a wrong operation.
VOX_API vox_field* vox_edit(const vox_field* field, const vox_op* ops, uint32_t count, vox_edit_info* info);
// Where two fields of one grid differ; empty for nowhere, all of `b` for two grids. Costs by what they do not share.
VOX_API void vox_diff(const vox_field* a, const vox_field* b, vox_box* box);
// Every tile becomes the base's own: what vox_save_edits leaves out.
VOX_API vox_field* vox_as_base(const vox_field* field);

// ---- questions --------------------------------------------------------------------------------------------------

VOX_API float vox_height_at(const vox_field* field, float x, float z); // the topmost surface
VOX_API float vox_density_at(const vox_field* field, const float p[3]); // metres to the surface, roughly; below zero inside
VOX_API uint32_t vox_material_at(const vox_field* field, const float p[3]); // of the matter at or next below the point
// The topmost surface over a rectangle of columns: heights in VOX_UNIT parts of a voxel over the origin, materials.
VOX_API void vox_read_top(const vox_field* field, uint32_t x, uint32_t z, uint32_t w, uint32_t h, uint16_t* heights,
    uint8_t* materials);
// The surfaces one can stand on in a column, from the top down: heights in world metres. Answers their count.
VOX_API uint32_t vox_floors(const vox_field* field, float x, float z, float clearance, float* out, uint32_t cap);
VOX_API float vox_sky(const vox_field* field, const float p[3], const float n[3]); // the open share of the sky, 0..1

VOX_API int vox_tile_edited(const vox_field* field, uint32_t x, uint32_t z); // the tile of VOX_TILE columns

// ---- the file ---------------------------------------------------------------------------------------------------

typedef void (*vox_sink)(void* ctx, const void* data, uint64_t size);
VOX_API int vox_save(const vox_field* field, vox_sink sink, void* ctx);
VOX_API vox_field* vox_load(const void* data, uint64_t size);
// What edits made of a base: whole tiles. Applied over another base of the same grid they win where they lie.
VOX_API int vox_save_edits(const vox_field* field, vox_sink sink, void* ctx);
VOX_API vox_field* vox_load_edits(const vox_field* base, const void* data, uint64_t size, vox_box* box);

// ---- meshes -----------------------------------------------------------------------------------------------------

// A position is in VOX_UNIT parts of the level's cell from the chunk's corner, y from the field's lowest, less 32768:
// world = origin + (p + (0, 32768, 0)) * voxel * 2^level / VOX_UNIT. `morph*` is where the vertex lies on the next level.
typedef struct vox_vertex
{
    int16_t p[3];
    uint8_t sky, morph_sky;      // the open share of the sky, 255 = all
    int16_t morph_p[3];
    uint16_t corner;             // 0..2: which of `material` is the vertex's own
    int8_t n[2], morph_n[2];     // octahedral
    uint8_t material[3], spare;  // of the triangle's corners; VOX_NO_MATERIAL: the surface's map says it
} vox_vertex;

typedef struct vox_mesh
{
    uint32_t id;                 // of the stream: reused after it was named in vox_frame::freed
    uint32_t level;
    int32_t x, z;                // chunks of the level
    const vox_vertex* vertices;
    const uint16_t* indices;     // a triangle list
    uint32_t vertex_count, index_count;
    vox_box box;
} vox_mesh;

// One chunk at once, for a tool: release it with vox_mesh_free.
VOX_API vox_mesh* vox_build_mesh(const vox_field* field, uint32_t level, int32_t x, int32_t z, int with_sky);
VOX_API void vox_mesh_free(vox_mesh* mesh);

// ---- the stream: which chunks to draw, meshed by its own threads ---------------------------------------------------

typedef struct vox_stream_desc
{
    uint32_t threads;  // 0: by the machine
    float detail;      // the finest level's reach over the least one (1 = VOX_CHUNK * 4 voxels)
    uint32_t sky;      // compute the open sky at the vertices
} vox_stream_desc;

typedef struct vox_draw
{
    uint32_t mesh;
} vox_draw;

typedef struct vox_frame
{
    const vox_mesh* uploads;  // the meshes to take in before drawing; valid until the next update
    uint32_t upload_count;
    const uint32_t* freed;    // ids no draw names any more
    uint32_t freed_count;
    const uint32_t* draws;    // the ids of this frame's chunks
    uint32_t draw_count;
    uint32_t pending;         // chunks on their way
    uint32_t serial;          // changes with the draw list
} vox_frame;

VOX_API vox_stream* vox_stream_create(const vox_stream_desc* desc);
VOX_API void vox_stream_destroy(vox_stream* stream);
VOX_API void vox_stream_detail(vox_stream* stream, float detail); // owner's thread
// The field to draw from now on; `box` is what changed since the one before (null: all of it). The chunks of one change
// take the old ones' place in one frame. Owner's thread.
VOX_API void vox_stream_set(vox_stream* stream, const vox_field* field, const vox_box* box);
// Owner's thread. `upload_bytes` bounds what one frame takes in; `wait` waits for all that the view needs.
VOX_API void vox_stream_update(vox_stream* stream, const float eye[3], uint64_t upload_bytes, int wait, vox_frame* out);
// The distances of a level: a vertex keeps its own place to start[level] and stands on the next one's from end[level].
// The distance is level (x and z) with the eye's height over the field's top as its third side.
VOX_API void vox_stream_morph(const vox_stream* stream, float start[VOX_MAX_LEVELS], float end[VOX_MAX_LEVELS], float* eye_over);

// ---- collision --------------------------------------------------------------------------------------------------

typedef struct vox_triangle
{
    uint32_t v[3];
    uint32_t dummy; // vox_collider_desc::dummies of the face's material
} vox_triangle;

typedef struct vox_hit
{
    const float* v[3];
    uint32_t id;     // of the triangle in vox_collider_triangles
    uint32_t dummy;
    float range, u, v_;
} vox_hit;

typedef struct vox_collider_desc
{
    uint32_t first_triangle, first_vertex; // the room before the terrain's own, the caller's (vox_collider_room)
    uint64_t budget;                       // bytes of chunks kept
    uint32_t dummies[VOX_MAX_MATERIALS];
} vox_collider_desc;

#define VOX_RAY_CULL 1u    // faces seen from behind are no hit
#define VOX_RAY_FIRST 2u   // any hit ends the query
#define VOX_RAY_NEAREST 4u // the nearest hit only

VOX_API vox_collider* vox_collider_create(const vox_collider_desc* desc);
VOX_API void vox_collider_destroy(vox_collider* collider);
// A chunk changed or left is kept for a while: an index a query answered stays readable for two seconds at least.
VOX_API void vox_collider_set(vox_collider* collider, const vox_field* field, const vox_box* box); // one caller at a time
VOX_API void vox_collider_tick(vox_collider* collider);                                             // one caller at a time
// Changes whenever triangles left or could have come: what a caller keeps of them between two steps holds while it is the
// same.
VOX_API uint32_t vox_collider_serial(const vox_collider* collider);
// The arrays the ids index, the same for the collider's life. The caller's room in front: memory for its first entries.
VOX_API vox_triangle* vox_collider_triangles(vox_collider* collider);
VOX_API float* vox_collider_vertices(vox_collider* collider);
VOX_API int vox_collider_room(vox_collider* collider, uint32_t triangles, uint32_t vertices);
// `hits` are passed on in batches, in no order.
typedef void (*vox_emit)(void* ctx, const vox_hit* hits, uint32_t count);
VOX_API uint32_t vox_ray(vox_collider* collider, const float start[3], const float dir[3], float range, uint32_t mode, vox_hit* hit);
VOX_API void vox_ray_all(vox_collider* collider, const float start[3], const float dir[3], float range, uint32_t mode, vox_emit emit, void* ctx);
VOX_API void vox_box_query(vox_collider* collider, const float middle[3], const float half[3], vox_emit emit, void* ctx);
VOX_API uint64_t vox_collider_bytes(const vox_collider* collider);

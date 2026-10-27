// C interface to the VoxelTech Rust crates (crates/bridge/src/lib.rs and gameplay.rs).
// The Unreal game uses it to bake and mesh blocks, creatures and items, and to
// move creatures, with the same code as
// blocktool and the server. Keep this file in step with the Rust.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* UTF-8 text that is not null-terminated. */
typedef struct VtText
{
	const char* data;
	size_t length;
} VtText;

typedef struct VtDefinitionFile
{
	VtText path; /* such as "blocks/stone.json" */
	VtText text;
} VtDefinitionFile;

typedef struct VtPaletteEntry
{
	uint16_t number;
	VtText variant; /* such as "voxeltech:log/oak" */
} VtPaletteEntry;

/* A finished mesh. Positions are in blocks relative to the section's corner,
 * x east, y up, z south; triangles wind counter-clockwise seen from outside.
 * The arrays stay valid until vt_mesh_free. */
typedef struct VtMesh
{
	const float* positions;  /* 3 per vertex */
	const float* normals;    /* 3 per vertex */
	const float* tangents;   /* 3 per vertex: where texture u grows */
	const float* bitangents; /* 3 per vertex: where texture v grows */
	const float* uvs;        /* 2 per vertex: 0 to 1 across the face (a details skirt stands on its face's edge) */
	const uint32_t* tiles;   /* 1 per vertex: the face's atlas tile */
	const uint8_t* colors;   /* 4 per vertex, RGBA: terrain faces keep blend bits in R, a random-turn flag in G (255 or 0), open sides in A;
	                          * details volumes keep in B how deep in the volume a vertex lies (0 on the shell, 255 on the face) */
	const float* neighbors;  /* 4 per vertex: tiles of the flush faces past +u, -u, +v, -v (-1 for none) */
	size_t vertex_count;
	const uint32_t* indices;
	size_t index_count;
	void* owner;
} VtMesh;

typedef struct VtTerrain VtTerrain;

/* Builds the terrain from the server's definition files and block palette.
 * Returns NULL on a broken definition and writes the reason to *error
 * (free it with vt_free_error). */
VtTerrain* vt_terrain_new(const VtDefinitionFile* files, size_t file_count, const VtPaletteEntry* palette, size_t palette_count, char** error);
void vt_terrain_free(VtTerrain* terrain);

/* Exact full-depth columns. Near and far terrain share this immutable seeded plan.
 * Creation and generation run on workers, independently of far-terrain rendering. */
typedef struct VtWorldGenerator VtWorldGenerator;
typedef struct VtWorldGeneratorInfo { int32_t half_size, height, sea_level; } VtWorldGeneratorInfo;
typedef struct VtGeneratedPart { uint16_t cell, part; } VtGeneratedPart;
typedef struct VtGeneratedFacing { uint16_t cell; uint8_t facing; } VtGeneratedFacing;
typedef struct VtGeneratedSection
{
	uint8_t level;
	const uint16_t* blocks; /* exactly 3375, x then z then y */
	const VtGeneratedPart* parts;
	size_t part_count;
	const VtGeneratedFacing* facings;
	size_t facing_count;
} VtGeneratedSection;
typedef struct VtGeneratedColumn
{
	const VtGeneratedSection* sections;
	size_t section_count;
	void* owner;
} VtGeneratedColumn;
VtWorldGenerator* vt_world_generator_new(const VtTerrain* terrain, uint64_t seed, char** error);
void vt_world_generator_free(VtWorldGenerator* generator);
VtWorldGeneratorInfo vt_world_generator_info(const VtWorldGenerator* generator);
bool vt_world_generate_column(const VtWorldGenerator* generator, int32_t x, int32_t z, VtGeneratedColumn* out);
void vt_generated_column_free(VtGeneratedColumn column);

/* The ID of the world type players start in. Valid while the terrain lives. */
VtText vt_terrain_home_world_type(const VtTerrain* terrain);

/* Meshes one section from 17 * 17 * 17 palette numbers: the section plus a
 * one-block border from its six neighbors, x fastest, then z, then y, 0 for
 * missing neighbors. Solid, cutout and lit vertices carry their block's open sides
 * in the color alpha (bit i for direction i: +x, -x, +y, -y, +z, -z).
 * Safe to call from many threads at once. */
typedef struct VtChunkMeshes
{
	VtMesh solid;   /* opaque blocks' flat faces: terrain material, collision */
	VtMesh cutout;  /* see-through blocks' (leaves) flat faces: cut-out material */
	VtMesh lit;     /* flat faces of opaque blocks that give light (lamps): terrain material, collision, casts no shadows */
	VtMesh details; /* volumes over faces of blocks with raised details (a shell, and skirts along open edges): details material */
	VtMesh liquid;  /* liquid surfaces: liquid material, no collision */
} VtChunkMeshes;

VtChunkMeshes vt_terrain_mesh(const VtTerrain* terrain, const uint16_t* padded_blocks, const uint8_t* padded_facings);
void vt_mesh_free(VtMesh mesh); /* free each mesh of a VtChunkMeshes */

/* The voxel atlas: every block's full 31-cube of colors as 31 height slices
 * of 32 by 32 RGBA8 texels (alpha 255 solid, 0 empty). Shape i (the atlas
 * tile index / 6) owns slices 31 * i to 31 * i + 30, one per height y;
 * inside a slice, column x, row z. */
typedef struct VtVoxelAtlas
{
	uint32_t slices_per_row;
	uint32_t width;
	uint32_t height;
	const uint8_t* pixels; /* valid while the terrain lives */
} VtVoxelAtlas;

VtVoxelAtlas vt_terrain_voxel_atlas(const VtTerrain* terrain);

/* Whether a palette number is a liquid, such as water. */
bool vt_terrain_is_liquid(const VtTerrain* terrain, uint16_t number);

/* Whether a palette number is a see-through terrain block (leaves), drawn cut out: light from the sky passes it. */
bool vt_terrain_is_see_through(const VtTerrain* terrain, uint16_t number);

/* A plant's voxel mesh (grass, flowers, a torch), centered on its block's bottom face, in
 * blocks; empty (vertex_count 0) for any other block. A block with light marks its glowing
 * voxels with vertex alpha 255 (0 for the rest). Each vertex's uv is how its voxel takes light:
 * roughness, then specular (0 to 1). Free it with vt_mesh_free. */
VtMesh vt_terrain_plant_mesh(const VtTerrain* terrain, uint16_t number);

/* Which way a placed block faces, numbered as content's Facing::ALL: up unless it hangs on a wall
 * (a wall torch faces away from its wall). */
enum
{
	VT_FACING_UP = 0,
	VT_FACING_DOWN = 1,
	VT_FACING_NORTH = 2,
	VT_FACING_EAST = 3,
	VT_FACING_SOUTH = 4,
	VT_FACING_WEST = 5,
};

/* A plant's voxel mesh on a wall (a wall torch), placed like vt_terrain_plant_mesh and drawn
 * hanging on a south wall facing north; empty for blocks without one (on a wall they show their
 * own mesh turned). Free it with vt_mesh_free. */
VtMesh vt_terrain_wall_mesh(const VtTerrain* terrain, uint16_t number);

/* Whether a ray from origin (blocks from the block's lowest corner: x, height, z) along direction
 * hits the block of a palette number facing facing (VT_FACING_*): anywhere in its cube for a full
 * block, only on one of its voxels for a plant (a torch's stick, not the air beside it). A plant
 * facing up is drawn turned turns quarter turns from north (a meadow's random turn); one facing a
 * side is turned to it. */
bool vt_terrain_aim_hits(const VtTerrain* terrain, uint16_t number, uint8_t facing, uint8_t turns,
	const float origin[3], const float direction[3]);

/* A box in a block: its lowest and highest corners, in blocks from the block's lowest corner
 * (x, height, z). */
typedef struct VtBox
{
	float low[3];
	float high[3];
} VtBox;

/* The box around what can be aimed at in a block (as vt_terrain_aim_hits takes it): the whole
 * cube for a full block, the box its voxels fill for a plant. */
VtBox vt_terrain_aim_box(const VtTerrain* terrain, uint16_t number, uint8_t facing, uint8_t turns);

/* Where part `part` of a block facing `facing` is from its first part, in blocks (x east, y up, z south), into
 * out_offset (3 values). False, leaving it alone, for a part the block does not have (and for air). */
bool vt_terrain_part_offset(const VtTerrain* terrain, uint16_t number, uint8_t facing, uint16_t part, int32_t* out_offset);

/* How many cells a block takes: 1 for most blocks (and air), 2 for a tall torch. */
uint16_t vt_terrain_parts(const VtTerrain* terrain, uint16_t number);

/* The light a block gives off, such as a torch's: level is how many blocks it reaches (1 to 15, 0 for none),
 * color its sRGB color, flicker how much it flickers like a flame (0 steady to 1). */
typedef struct VtLight
{
	uint8_t level;
	uint8_t color[3];
	float flicker;
} VtLight;

VtLight vt_terrain_light(const VtTerrain* terrain, uint16_t number);

/* How one palette number takes part in the voxel lighting (index = palette number). */
typedef struct VtLightBlock
{
	/* 0: sun and light pass freely (air, unknown numbers, liquids); 1: a full opaque cube, stops sky light,
	 * block light and sun rays; 2: a partial shape (plants, leaves, torches): sun rays are traced through
	 * `shape`, sky and block light pass losing `filter` levels. */
	uint8_t kind;
	/* Extra levels sky and block light lose entering this cell: 0 air and plants, 1 leaves (see-through
	 * terrain blocks), 2 water and other liquids that are not lava-like, 15 opaque blocks and liquids that
	 * glow (lava). */
	uint8_t filter;
	/* Block light this cell gives, 0..15 per channel: round(light.level * channel / 255) of the block's
	 * light (level and color); 0 when it has none. */
	uint8_t emit_r;
	uint8_t emit_g;
	uint8_t emit_b;
	/* 1 when sky light falling straight down stops being "direct sky" here: opaque blocks, see-through
	 * terrain blocks (leaves) and liquids; 0 for air and plants. */
	uint8_t stops_sky_column;
	uint8_t reserved[2];
	/* 8x8x8 cells over the block, bit (x + 8*(y + 8*z)) of the 512 bits (word = bit/32, bit-in-word = bit%32),
	 * y up in block space (the block's voxel model axes: x, y up, z). Cell i covers voxels
	 * [floor(i*31/8), floor((i+1)*31/8)) on each axis of the 31-voxel block; set when at least half of that
	 * cell's voxels are solid for opaque and see-through blocks (leaves), and when an eighth are for plants and
	 * torches (a thin stem still casts a thin shadow). All 512 set for kind 1, none for kind 0. */
	uint32_t shape[16];
} VtLightBlock;

/* Writes the entries for palette numbers 0..min(capacity, palette size)-1 into out and returns the palette
 * size (the highest palette number + 1). Call with capacity 0 (out may be null) to get the size. */
size_t vt_terrain_light_blocks(const VtTerrain* terrain, VtLightBlock* out, size_t capacity);

/* The average color seen looking down on a block (sRGB), which maps draw it in; found is false for air. */
typedef struct VtTopColor
{
	bool found;
	uint8_t color[3];
} VtTopColor;

VtTopColor vt_terrain_top_color(const VtTerrain* terrain, uint16_t number, uint8_t facing);

/* Whether blocks of this palette number play ambient effects (a torch's flame, leaves falling):
 * their spots go to vt_effects_set_column. */
bool vt_terrain_has_ambient_effects(const VtTerrain* terrain, uint16_t number);

/* Fluid family (source palette number, 0 for other blocks), amount 1..8, state and visual effects. */
typedef struct VtFluid
{
	uint16_t family;
	uint8_t amount;
	uint8_t falling;
	uint8_t contact;
	uint8_t waterfall;
	float spacing;
	float interval;
} VtFluid;

VtFluid vt_terrain_fluid(const VtTerrain* terrain, uint16_t number);
/* cells: 3x2x3 palette numbers, x fastest, then z, then y (own cell at [1,0,1]).
 * block: its three world coordinates. out: four corner heights, indexed x*2+z. */
void vt_terrain_fluid_heights(const VtTerrain* terrain, const uint16_t* cells, const int32_t* block, float* out);
/* One linear RGBA8 texel per tile: scroll U/V (128 zero, +/-127 full speed), glow*127,
 * alpha bits 0..6 pulse*127, bit 7 the molten-surface flag. */
const uint8_t* vt_terrain_appearance_pixels(const VtTerrain* terrain);

/* The tile atlas: one tile per block face with its voxel colors (RGB) and
 * relief height (A: 255 on the face, lower in dents). */
typedef struct VtAtlas
{
	uint32_t tiles_per_row;
	uint32_t tile_rows;
	uint32_t tile_texels;  /* 32 for face tiles: 31 voxels plus one padding texel */
	uint32_t mip_count;
	float relief_depth;    /* depth of the lowest height, as a share of a block side */
	/* Face tiles' alpha: for see-through blocks the height (0 for a gap); for solid blocks 255 minus how brightly the
	 * voxel glows (0 for a light's glow colors, 255 - round(strength * 255) for a 'glow' color, 255 for none). */
} VtAtlas;

VtAtlas vt_terrain_atlas(const VtTerrain* terrain);

/* RGBA8 pixels of one mip level. Mip 0 is tiles_per_row * tile_texels wide
 * and tile_rows * tile_texels tall; each level halves both. Valid while the terrain lives. */
const uint8_t* vt_terrain_atlas_mip(const VtTerrain* terrain, uint32_t level);

/* How the details atlas is laid out: one tile per face of each block with details, holding the
 * face's whole details pattern (4 by 4 blocks), tile_texels the pattern plus one padding texel; no mips. */
VtAtlas vt_terrain_details_atlas(const VtTerrain* terrain);

/* RGBA8 pixels of the details atlas: each face's raised details pattern, color in RGB and, in alpha,
 * height * 28 + glow: the height in voxels (0 to 8, 0 for none, where the whole texel is 0) and how brightly
 * the texel's color glows (0 to 27, 27 as bright as a light's glow colors), so at most 251.
 * Decode with height = floor(a / 28), glow = (a - height * 28) / 27. Valid while the terrain lives. */
const uint8_t* vt_terrain_details_atlas_pixels(const VtTerrain* terrain);

/* How each voxel takes light (its block's 'surface'): roughness (varied per voxel), specular, metallic, and in alpha
 * its facets (how far its face tilts at random), all 0 to 255. vt_terrain_surface_atlas_mip is laid out like
 * vt_terrain_atlas_mip (same mips), vt_terrain_details_surface_pixels like vt_terrain_details_atlas_pixels (all 0
 * where there is no detail). Valid while the terrain lives. */
const uint8_t* vt_terrain_surface_atlas_mip(const VtTerrain* terrain, uint32_t level);
const uint8_t* vt_terrain_details_surface_pixels(const VtTerrain* terrain);

void vt_free_error(char* error);

/* ---- Far terrain (crates/horizon, through crates/bridge/src/horizon/) ---- */

/* After Voxy: the world as cubes of 30 by 30 by 30 cells, a cell at level L being 2^L blocks on each side
 * (levels 0 to 13). A tile is one level's stack of cubes (nodes) over a 30 by 30 cell square: tile (level, x, z)
 * spans blocks x * 30 * 2^level to (x + 1) * 30 * 2^level on x, the same on z, and the whole world's height. */
typedef struct VtHorizon VtHorizon;

/* The world generator of the home world for the seed, from the server's definitions and palette. Expensive:
 * create once, on a worker. Returns NULL and an error freed with vt_free_error on invalid content. The terrain
 * need only live for this call. */
VtHorizon* vt_horizon_new(const VtTerrain* terrain, uint64_t seed, char** error);
void vt_horizon_free(VtHorizon* horizon);
/* A hash of the source files far tiles are made by (the generator, content, meshers, far terrain), taken when
 * the library is built: key cached tiles on it, so tiles made by other code are never reused. */
uint64_t vt_horizon_generator_hash(void);

typedef struct VtHorizonInfo
{
	int32_t half_size; /* the world spans -half_size to half_size blocks on x and z */
	int32_t height;    /* blocks */
	int32_t sea_level; /* blocks */
} VtHorizonInfo;

VtHorizonInfo vt_horizon_info(const VtHorizon* horizon);

/* A section players edited: 3375 palette numbers, x fastest, then z, then y. */
typedef struct VtHorizonEditedSection
{
	int32_t chunk_x, chunk_z, level;
	const uint16_t* blocks;
	const uint8_t* facings; /* 3375 dense facing numbers, or NULL for all up */
	const uint16_t* parts; /* 3375 dense part numbers, or NULL for all zero */
} VtHorizonEditedSection;

/* One merged rectangle, 8 bytes. low: the corner cell inside its node (x, y, z: 5 bits each, from bit 0),
 * width - 1 and height - 1 along the face's u and v axes (5 bits each, from bit 15), the direction (3 bits from
 * bit 25: +x, -x, +y, -y, +z, -z) and the sky light in front of it (4 bits from bit 28, 0 to 15). high: the tile
 * atlas tile (16 bits), then bit 16 when the tile's alpha holds glow, then from bit 17 (10 bits) a liquid's inset: how
 * many blocks below the top of its cells its surface lies. A face's u axis is the next axis after its own (x, y, z
 * wrapping), v the one after that. Matches FVoxelHorizonQuad in VoxelHorizonRendering. */
typedef struct VtHorizonQuad
{
	uint32_t low, high;
} VtHorizonQuad;

#define VT_HORIZON_BUCKETS 7 /* opaque faces by direction (+x, -x, +y, -y, +z, -z), then translucent fluid faces */

/* Canonical quad neighbor atlas tiles (+u, -u, +v, -v). Flags: blend bits 0..3, rotation bit 4, fluid bit 5.
 * For a fluid face, reserved packs four 7-bit top heights in units of 1/96 block, at (x * 2 + z) * 7. */
typedef struct VtHorizonSurface
{
	uint16_t tiles[4];
	uint32_t flags;
	uint32_t reserved;
} VtHorizonSurface;

/* One node of a tile: node n spans cell rows 30 * n to 30 * n + 29. Quads by bucket: counts[0] of bucket 0
 * first, and so on. low and high: the lowest and highest heights the quads reach, in blocks. */
typedef struct VtHorizonNode
{
	int32_t node, low, high;
	uint32_t counts[VT_HORIZON_BUCKETS];
	const VtHorizonQuad* quads;
	size_t quad_count;
	const VtHorizonSurface* surfaces;
	size_t surface_count;
} VtHorizonNode;

typedef struct VtHorizonTile
{
	const VtHorizonNode* nodes; /* only nodes holding quads, bottom up */
	size_t node_count;
	void* owner;
	int32_t detail_error;
	uint32_t reserved;
} VtHorizonTile;

/* Builds one tile, reading at most samples by samples generator columns per cell and, in a coarse cell, the top of
 * surface_samples by surface_samples more (1 reads none), with the edited sections it touches (its square and one
 * cell around). Thread-safe. Returns false, with an empty output, when cancelled (polled with context) said so
 * midway. */
bool vt_horizon_build(const VtHorizon* horizon, uint8_t level, int32_t x, int32_t z,
	const VtHorizonEditedSection* sections, size_t section_count, uint32_t samples, uint32_t surface_samples,
	bool (*cancelled)(const void*), const void* context, VtHorizonTile* output);
void vt_horizon_free_tile(VtHorizonTile tile);

/* Blocks: x east, y up, z south. range: how far far terrain reaches at least, 0 for the whole world. scale: pixels a block covers one block away
 * (half the viewport width over the tangent of half the field of view). planet_radius 0 keeps the world flat;
 * otherwise far terrain curves down past flat blocks, as the vertex factory draws it. */
typedef struct VtHorizonView
{
	double camera[3];
	double range, scale, pixel_error, planet_radius, flat;
} VtHorizonView;

typedef struct VtHorizonWanted
{
	int32_t x, z;
	uint8_t level;
	uint8_t split; /* 1 when the camera wants the tile's four children instead */
	uint8_t reserved[2];
} VtHorizonWanted;

typedef struct VtHorizonSelection
{
	const VtHorizonWanted* tiles; /* parents before their children */
	size_t count;
	void* owner;
} VtHorizonSelection;

/* The tiles a camera wants: each splits while its cells look bigger than pixel_error, and none the planet's
 * curve hides. heights writes a built tile's lowest and highest block into heights[0] and heights[1], its observed
 * local reconstruction error into heights[2], and returns
 * true, or returns false for a tile not built yet, which then waits to be built before it splits. heights is
 * called on the calling thread only. */
VtHorizonSelection vt_horizon_select(const VtHorizon* horizon, const VtHorizonView* view,
	bool (*heights)(const void* context, uint8_t level, int32_t x, int32_t z, int32_t* heights), const void* context);
void vt_horizon_free_selection(VtHorizonSelection selection);
/* How far far terrain reaches from the view: its range, from any height (the game's fog barrier hides everything
 * there); 0 for the whole world. vt_horizon_select wants no tile lying wholly past it. */
double vt_horizon_reach(const VtHorizon* horizon, const VtHorizonView* view);

/* ---- Creatures, items and movement (crates/bridge/src/gameplay.rs) ---- */

typedef struct VtGameplay VtGameplay;

/* Built from the same definition files and palette as the terrain. Returns
 * NULL on a broken definition and writes the reason to *error. */
VtGameplay* vt_gameplay_new(const VtDefinitionFile* files, size_t file_count, const VtPaletteEntry* palette, size_t palette_count, char** error);
void vt_gameplay_free(VtGameplay* gameplay);

/* Creatures are numbered from 0. This is the one players are. */
uint32_t vt_player_entity(const VtGameplay* gameplay);

typedef struct VtEntityInfo
{
	float width;      /* hitbox, in blocks */
	float height;
	float eye_height;
	uint32_t part_count;
	uint32_t equipment_slot_count;
	VtText name;      /* such as "Pig"; lives as long as the gameplay */
} VtEntityInfo;

VtEntityInfo vt_entity_info(const VtGameplay* gameplay, uint32_t entity);

/* A value the server keeps for each creature of a type, such as health, shown as a bar. Its texts live as long as the
 * gameplay. */
typedef struct VtStat
{
	VtText id;          /* such as "health": the server's my_stat rows name it */
	VtText name;
	float max;
	uint8_t color[3];   /* its bar's color, sRGB */
	VtText icon;        /* the icon ID beside its bar */
} VtStat;

/* A creature's stats, in file order. */
uint32_t vt_entity_stat_count(const VtGameplay* gameplay, uint32_t entity);
VtStat vt_entity_stat(const VtGameplay* gameplay, uint32_t entity, uint32_t stat);

/* An icon from definitions/icons: width by height RGBA8, rows top to bottom; the pixels live as long as the gameplay. */
typedef struct VtIcon
{
	uint32_t width;
	uint32_t height;
	const uint8_t* rgba;
} VtIcon;

/* Fills out with icon id; false when there is no such icon. */
bool vt_icon(const VtGameplay* gameplay, VtText id, VtIcon* out);
/* The icon ID a weather type shows, or an empty text when it has none. It lives as long as the gameplay. */
VtText vt_weather_type_icon(const VtGameplay* gameplay, VtText weather_type);

/* The icon IDs a world type shows beside its clock, temperature, humidity and wind; they live as long as the gameplay. */
typedef struct VtWorldIcons
{
	VtText clock;        /* its sky's clock_icon, or empty when it has no sky */
	VtText temperature;  /* its weather's temperature_icon, or empty when it has no weather */
	VtText humidity;     /* its weather's humidity_icon, or empty when it has no weather */
	VtText wind;         /* its weather's wind_icon (drawn pointing up), or empty when it has no weather */
} VtWorldIcons;

VtWorldIcons vt_world_icons(const VtGameplay* gameplay, VtText world_type);

/* The name of a world type's biome by index (as vt_weather_place gives it), or an empty text when there is none. It
 * lives as long as the gameplay. */
VtText vt_world_biome_name(const VtGameplay* gameplay, VtText world_type, uint32_t index);

typedef struct VtPart
{
	VtText name;
	float pivot[3];      /* the joint, in blocks from between the feet: x front, y up, z right */
} VtPart;

VtPart vt_entity_part(const VtGameplay* gameplay, uint32_t entity, uint32_t part);

/* One creature's animation (crates/animation): its eased inputs and which way its body faces. */
typedef struct VtAnimator VtAnimator;

/* What the game sees a creature doing this frame. */
typedef struct VtObserved
{
	float velocity[3];   /* blocks per second: x east, y up, z south */
	bool on_ground;
	bool flying;
	bool swinging;       /* breaking, placing or attacking: its arm swings again and again while this holds */
	float look_yaw;      /* degrees around from east toward south */
	float look_pitch;    /* degrees up */
	uint32_t actions;    /* bit n set while it does action n of crates/content ACTIONS (crouch, eat, place, sit) */
} VtObserved;

/* Where one part's mesh goes, in blocks from between the feet (x front, y up, z right): where the mesh's own
 * x, y and z axes point, and where its joint lands. */
typedef struct VtPlacement
{
	float axes[3][3];
	float at[3];
} VtPlacement;

/* seed tells creatures apart, so a herd does not move in step. Free with vt_animator_free. */
VtAnimator* vt_animator_new(uint32_t seed);
void vt_animator_free(VtAnimator* animator);
/* Moves the creature's animation on by seconds: writes one placement per part to out_parts (part order) and
 * returns the yaw its body faces (degrees around from east toward south). */
float vt_animator_step(VtAnimator* animator, const VtGameplay* gameplay, uint32_t entity, float seconds, const VtObserved* observed,
	VtPlacement* out_parts);

/* A creature's route, from the server's creature_route row (see crates/movement route.rs). */
typedef struct VtRoute
{
	uint32_t gait;               /* 0 walking, 1 hopping, 2 flying */
	double speed;                /* blocks per second */
	double rest;                 /* hopping: seconds on the ground before each hop */
	bool lands;                  /* flying: it lands on the last point instead of hovering there */
	const double (*points)[3];   /* point_count feet points, x east, y up, z south; the first where it set off */
	uint32_t point_count;
} VtRoute;

/* Where a creature is on its route, and how it moves there. */
typedef struct VtRouteSample
{
	double position[3];   /* the point between its feet */
	double velocity[3];   /* blocks per second */
	bool on_ground;
	bool flying;
	bool arrived;         /* it reached the last point */
} VtRouteSample;

/* Where creature entity is seconds after it set off on route, in a world of type world_type (its gravity; the
 * home world's when unknown): the same function the server reads creatures' positions with. */
VtRouteSample vt_route_sample(const VtGameplay* gameplay, VtText world_type, uint32_t entity, const VtRoute* route, double seconds);

/* Slot N of the creature is slot N of the server's equipment container. */
VtText vt_entity_equipment_slot(const VtGameplay* gameplay, uint32_t entity, uint32_t slot);

/* The entity number of a creature ID ("voxeltech:pig"), or -1 for an unknown one. */
int32_t vt_entity_index(const VtGameplay* gameplay, VtText id);

/* Meshes every part in the default appearance, wearing the given item IDs
 * (items it cannot wear are skipped; a wearable ID, such as a creature's variant, shows that wearable), as the creature numbered seed (colors a
 * wearable varies stay the same for the same seed). Writes part_count meshes to
 * out_meshes, positions in blocks relative to each part's joint, colors in the
 * vertex colors, alpha 255 minus how brightly the voxel glows. Free each with vt_mesh_free. */
void vt_entity_mesh(const VtGameplay* gameplay, uint32_t entity, const VtText* worn_items, size_t worn_count, uint32_t seed,
	VtMesh* out_meshes);

/* Draws one part (such as "head") seen from the front, in the default appearance wearing the given item IDs:
 * size * size RGBA8, rows top to bottom, transparent where empty. Returns false when there is no part of that name. */
bool vt_entity_part_icon(const VtGameplay* gameplay, uint32_t entity, VtText part, const VtText* worn_items, size_t worn_count,
	uint32_t size, uint8_t* out_rgba);

/* Draws the whole creature wearing the given item IDs, turned yaw degrees from facing the viewer, seen a little from above:
 * size * size RGBA8, rows top to bottom, transparent where empty. */
void vt_entity_picture(const VtGameplay* gameplay, uint32_t entity, const VtText* worn_items, size_t worn_count, float yaw,
	uint32_t size, uint8_t* out_rgba);

typedef struct VtItem
{
	VtText name;
	uint32_t stack;       /* how many fit in one slot of a player's containers (vt_slot_limit for any container) */
	int32_t worn_entity;  /* the creature and equipment slot it is worn in, or -1 for both */
	int32_t worn_slot;
	bool block;           /* whether it places a block */
	int32_t spawns;       /* the creature it spawns (a spawn egg), or -1 */
	bool pours_fluid;     /* whether it holds a fluid it pours (a water bucket) */
	bool takes_fluid;     /* whether it is an empty container a fluid fills (a bucket) */
	bool tool;            /* whether it is a tool; the tool fields are zero (and the kind empty) when not */
	VtText tool_kind;     /* such as "pickaxe" */
	uint32_t tool_harvest;    /* the highest harvest level it reaches */
	float tool_speed;         /* how many times faster than a hand it breaks blocks of its kind */
	uint32_t tool_durability; /* how many uses it lasts */
	float tool_damage;        /* health one hit takes from a creature */
	float fuel;           /* seconds it burns as fuel; 0 when it does not burn */
	uint8_t stacking;     /* VT_STACK_SINGLE, VT_STACK_LIMITED (up to stack_limit) or VT_STACK_FULL */
	uint32_t stack_limit; /* the most a slot holds for limited stacking, 1 for single, 0 for full */
} VtItem;

#define VT_STACK_SINGLE 0
#define VT_STACK_LIMITED 1
#define VT_STACK_FULL 2

/* Returns false for an unknown item ID. The name and tool kind live as long as the gameplay. */
bool vt_item(const VtGameplay* gameplay, VtText id, VtItem* out);

/* How many of an item one slot holds in a container whose full stack is `full` (the server's container.stack_limit):
 * the rule the server checks with. 0 for an unknown item. */
uint32_t vt_slot_limit(const VtGameplay* gameplay, VtText id, uint32_t full);

/* Item types: files in definitions/items and every placeable block, in ID order.
 * IDs live as long as the gameplay. */
uint32_t vt_item_count(const VtGameplay* gameplay);
VtText vt_item_id(const VtGameplay* gameplay, uint32_t index);

/* How many frames item id's icon loops through: 0 when it has nothing to draw, 1 when it is still, animated_frames (the
 * game's choice) when its block animates it (a torch's flame flickers). */
uint32_t vt_item_icon_frames(const VtGameplay* gameplay, VtText id, uint32_t animated_frames);

/* Draws frame `frame` of `frames` of an item's icon (a worn item's wearable, or a block's model, framed to fill the
 * square, with a thin dark outline): size * size RGBA8, rows top to bottom, transparent around it. Returns false when
 * the item has nothing to draw yet. */
bool vt_item_icon(const VtGameplay* gameplay, VtText id, uint32_t size, uint32_t frame, uint32_t frames, uint8_t* out_rgba);

/* Some number of one item. */
typedef struct VtItemCount
{
	VtText item;
	uint32_t count;
} VtItemCount;

/* A recipe: where it is made ("hand", in the inventory and at a workbench, or "workbench", only at one), how long one craft takes, what it makes, how many ingredients it uses, and how
 * its items lie in the 3x3 crafting grid. A shaped recipe is a drawing of width by height cells that fits anywhere in
 * the grid (never mirrored); a shapeless one takes its ingredients in any cells. */
typedef struct VtRecipe
{
	VtText id;
	VtText station;
	float seconds;
	VtItemCount result;
	uint32_t ingredient_count; /* both shapes: each item once, with how many grid cells hold it */
	bool shaped;
	uint32_t width;            /* shaped: the drawing's columns and rows, 1 to 3; 0 when shapeless */
	uint32_t height;
} VtRecipe;

/* Recipes in ID order; their texts live as long as the gameplay. */
uint32_t vt_recipe_count(const VtGameplay* gameplay);
void vt_recipe(const VtGameplay* gameplay, uint32_t index, VtRecipe* out);
/* What one craft uses: an item, or '#' and an item tag's ID for any of its items (vt_tag_member), and how many grid
 * cells hold it (one item per cell). */
VtItemCount vt_recipe_ingredient(const VtGameplay* gameplay, uint32_t index, uint32_t ingredient);
/* Cell N (below width * height) of a shaped recipe's drawing, row by row from the top left: its item (or '#' and an
 * item tag's ID), or an empty text for an empty cell. */
VtText vt_recipe_cell(const VtGameplay* gameplay, uint32_t index, uint32_t cell);

/* A machine's recipe (a furnace smelting an ore): the machine's ID and name, how long one run takes, and how many
 * items one run takes (each in its own input slot) and makes (each in its own output slot). */
typedef struct VtMachineRecipe
{
	VtText id;
	VtText machine;
	VtText machine_name;
	float seconds;
	uint32_t input_count;
	uint32_t output_count;
} VtMachineRecipe;

/* Machine recipes in ID order; their texts live as long as the gameplay. */
uint32_t vt_machine_recipe_count(const VtGameplay* gameplay);
void vt_machine_recipe(const VtGameplay* gameplay, uint32_t index, VtMachineRecipe* out);
/* What one run takes: an item, or '#' and an item tag's ID for any of its items, and how many. */
VtItemCount vt_machine_recipe_input(const VtGameplay* gameplay, uint32_t index, uint32_t input);
/* What one run makes: an item and how many. */
VtItemCount vt_machine_recipe_output(const VtGameplay* gameplay, uint32_t index, uint32_t output);

/* Tags: kind 0 groups items (recipes, machines), kind 1 placed block variants (the look panel). A tag's ID is like
 * "c:ores/iron"; its name is what players read, an empty text for a technical tag. Texts live as long as the gameplay. */
typedef struct VtTag
{
	VtText id;
	VtText name;
} VtTag;

#define VT_TAG_ITEM 0
#define VT_TAG_BLOCK 1

/* What a tag holds, in ID order; 0 members for no such tag. */
uint32_t vt_tag_member_count(const VtGameplay* gameplay, uint8_t kind, VtText tag);
VtText vt_tag_member(const VtGameplay* gameplay, uint8_t kind, VtText tag, uint32_t index);
/* The tags holding an item or a block variant, in ID order. */
uint32_t vt_tags_holding_count(const VtGameplay* gameplay, uint8_t kind, VtText member);
VtTag vt_tag_holding(const VtGameplay* gameplay, uint8_t kind, VtText member, uint32_t index);
/* Every tag of a kind, in ID order. */
uint32_t vt_tag_count(const VtGameplay* gameplay, uint8_t kind);
VtTag vt_tag(const VtGameplay* gameplay, uint8_t kind, uint32_t index);
/* The recipe the crafting grid makes, as its index in ID order, or -1. items and counts each hold the grid's 9 cells,
 * row by row from the top left: each cell's item ID (an empty text for an empty cell) and how many it holds.
 * out_crafts gets how many crafts the grid allows (the smallest count among occupied cells, up to 64), 0 when it
 * makes nothing. */
int32_t vt_match_grid(const VtGameplay* gameplay, const VtText* items, const uint32_t* counts, uint32_t* out_crafts);

/* Positions in blocks, x east, y up, z south. */
typedef struct VtMotion
{
	double position[3];  /* the point between the feet */
	double velocity[3];
	bool on_ground;
} VtMotion;

typedef struct VtMoveInput
{
	double direction[2]; /* along x and z; longer than 1 counts as 1 */
	bool jump;
	bool sprint;         /* run at the creature's run speed instead of walking */
	bool fly;            /* fly instead of walk (creatures with a fly speed) */
	double rise;         /* while flying: 1 up, -1 down, 0 hover */
	double speed;        /* multiplies the speed along x and z (walking, running, flying); 1 is normal */
} VtMoveInput;

/* What aiming and breaking need to know about a palette number (zeroes for air). */
typedef struct VtBlock
{
	bool targetable;  /* not air, not a liquid */
	float hardness;   /* seconds to break by hand in survival; below 0 when it never breaks */
	bool fluid_source; /* a fluid's still source, which an empty bucket takes up */
} VtBlock;

VtBlock vt_block(const VtGameplay* gameplay, uint16_t number);

/* What a placed block needs and does: the tool kind it wants (an empty text when any tool does) and the harvest level
 * that tool needs for it to drop (0: the tool only breaks it faster), and what right click on it opens. */
typedef struct VtBlockUse
{
	VtText harvest_tool;
	uint32_t harvest_level;
	uint8_t opens;            /* VT_OPENS_NOTHING, _WORKBENCH, _STORAGE or _MACHINE */
	uint32_t storage_slots;   /* storage: how many slots */
	VtText machine;           /* a machine: its ID and name, and how many input, fuel and output slots it has */
	VtText machine_name;
	uint32_t machine_inputs;
	uint32_t machine_fuel;
	uint32_t machine_outputs;
} VtBlockUse;

#define VT_OPENS_NOTHING 0
#define VT_OPENS_WORKBENCH 1
#define VT_OPENS_STORAGE 2
#define VT_OPENS_MACHINE 3

/* Fills out and returns true for a palette number holding a known variant (false for air). Texts live as long as
 * the gameplay. */
bool vt_block_use(const VtGameplay* gameplay, uint16_t number, VtBlockUse* out);
/* Seconds breaking the block at a palette number takes in survival holding item `item` (an empty text for an empty
 * hand): the rule the server checks with. Below 0 when it never breaks, 0 for air. */
float vt_break_seconds(const VtGameplay* gameplay, uint16_t number, VtText item);
/* Whether breaking it holding `item` gives its drops: false when it needs a better tool, and for air. */
bool vt_harvests(const VtGameplay* gameplay, uint16_t number, VtText item);

/* The palette number of the block at a position, 0 for air. */
typedef uint16_t (*VtBlockAt)(void* context, int32_t x, int32_t y, int32_t z);

/* Moves a creature by one 1/60 s step in a world of the given type (the
 * motion comes back unchanged for an unknown type). The server will run the same code to check moves. */
VtMotion vt_entity_step(const VtGameplay* gameplay, uint32_t entity, VtText world_type, VtMotion motion, VtMoveInput input, VtBlockAt block_at, void* context);

/* ---- Weather (crates/bridge/src/weather.rs) ---- */

typedef struct VtWeather VtWeather;

#define VT_WEATHER_MOST_PRECIPITATION 8

/* One world type's weather from the server's definitions, palette and world
 * seed. Returns NULL with *error set (free with vt_free_error) when it fails,
 * or NULL with *error left NULL when the world type has no weather. Read-only
 * afterwards: workers may place, sample and query events at the same time. */
VtWeather* vt_weather_new(const VtDefinitionFile* files, size_t file_count, const VtPaletteEntry* palette, size_t palette_count,
    VtText world_type, uint64_t seed, char** error);
void vt_weather_free(VtWeather* weather);

typedef struct VtWeatherInfo
{
	double sea_level;              /* in blocks */
	uint32_t type_count;           /* weather types, from the base weather up */
	uint32_t precipitation_count;  /* at most VT_WEATHER_MOST_PRECIPITATION */
	uint32_t effect_count;
} VtWeatherInfo;

VtWeatherInfo vt_weather_info(const VtWeather* weather);

/* Texts below live as long as the weather. */
typedef struct VtWeatherTypeInfo
{
	VtText id;
	VtText name;
} VtWeatherTypeInfo;

VtWeatherTypeInfo vt_weather_type(const VtWeather* weather, uint32_t index);

/* Lengths in blocks, speeds in blocks per second, density in particles per 1000 cubic blocks. */
typedef struct VtPrecipitationInfo
{
	VtText id;
	VtText name;
	float color[3];   /* sRGB 0 to 1 */
	float opacity;
	float width;
	float length;
	float fall_speed;
	float flutter;
	float wind_follow;
	float density;
	bool wets;
} VtPrecipitationInfo;

VtPrecipitationInfo vt_weather_precipitation(const VtWeather* weather, uint32_t index);

typedef struct VtEffectInfo
{
	VtText id;
	VtText name;
	VtText kind;      /* the game code that draws it: "lightning", "roll" */
	float reach;      /* how far from the player it happens, in blocks */
	VtText settings;  /* the kind's settings as JSON text, such as {"color":"#dfe6ff"} */
} VtEffectInfo;

VtEffectInfo vt_weather_effect(const VtWeather* weather, uint32_t index);

/* The lasting character of a place. Costs a few microseconds; keep it. */
typedef struct VtWeatherPlace
{
	uint32_t biome;       /* index into the world type's biomes */
	float temperature;    /* 0 to 1 */
	float humidity;       /* 0 to 1 */
	float elevation;      /* ground height above sea level, in blocks */
	float wind;           /* average km/h */
	float precipitation;  /* 0 to 100: about the share of time it rains or snows */
} VtWeatherPlace;

VtWeatherPlace vt_weather_place(const VtWeather* weather, double x, double z);

/* The server's weather rows: forced is a weather type index or -1. */
typedef struct VtWeatherOverrides
{
	int32_t forced;
	double forced_until;  /* UTC seconds */
	float wind;           /* km/h added everywhere */
	float precipitation;  /* added to every place's precipitation value */
} VtWeatherOverrides;

typedef struct VtWeatherSample
{
	uint32_t weather;     /* the type covering most of it */
	float clouds;         /* 0 to 1 */
	float darkness;       /* 0 to 1 */
	float fog;            /* 0 to 1 */
	float fog_color[3];   /* sRGB 0 to 1 */
	float wind_x;         /* km/h toward east */
	float wind_z;         /* km/h toward south */
	float gusts;          /* 0 to 1 */
	float precipitation[VT_WEATHER_MOST_PRECIPITATION]; /* 0 to 1 by precipitation index */
	float wetness;        /* 0 to 1 */
	float precipitation_value; /* with the offset */
} VtWeatherSample;

/* The weather at a place (from vt_weather_place at the same x, z) at UTC seconds time. */
VtWeatherSample vt_weather_sample(const VtWeather* weather, const VtWeatherPlace* place, double x, double z, double time,
    const VtWeatherOverrides* overrides);

typedef struct VtWeatherEvent
{
	uint32_t effect;  /* index of the effect */
	double x;
	double z;
	double time;      /* UTC seconds it starts */
	double ground;    /* ground or sea surface height, in blocks */
	uint64_t seed;
	float strength;
} VtWeatherEvent;

/* Effects starting at UTC times in [from, to) within reach of (x, z), by start
 * time. Writes at most capacity and returns how many it wrote. Every machine
 * gets the same events for the same window. */
size_t vt_weather_events(const VtWeather* weather, double x, double z, double from, double to, const VtWeatherOverrides* overrides,
    VtWeatherEvent* events, size_t capacity);

/* ---- Sky (crates/bridge/src/sky.rs) ---- */

typedef struct VtSky VtSky;

/* The world type's day and night, or null: with *error set (free with vt_free_error) when it
 * failed, or left null when the world type has no sky. */
VtSky* vt_sky_new(const VtDefinitionFile* files, size_t file_count, VtText world_type, char** error);
void vt_sky_free(VtSky* sky);

/* Directions are unit vectors in world axes: x east, y up, z south. */
typedef struct VtSkyInfo
{
	double day_seconds;
	uint32_t moon_count;
	double pole[3];  /* the axis the sky turns about */
} VtSkyInfo;

VtSkyInfo vt_sky_info(const VtSky* sky);

typedef struct VtSkyNow
{
	int64_t day;     /* days since the clock started */
	double time;     /* share of the day since midnight (0.5 is noon) */
	double turn;     /* radians the sky has turned about its pole since noon */
	double sun[3];
} VtSkyNow;

typedef struct VtMoonNow
{
	double direction[3];
	double age;      /* share of its cycle since new moon (0.5 is full) */
	double lit;      /* share of its face the sun lights */
	double size;     /* how wide it looks, in degrees */
} VtMoonNow;

/* The sky at UTC seconds utc, with the server's clock offset in seconds (world_clock). */
VtSkyNow vt_sky_now(const VtSky* sky, double utc, double offset);
/* One moon (below moon_count) at the same moment. */
VtMoonNow vt_sky_moon(const VtSky* sky, uint32_t moon, double utc, double offset);

/* ---- Effects (crates/bridge/src/effects.rs) ---- */

/* Visual effects (definitions/effects): particles that blocks play on and on
 * near the camera (a torch's flame, leaves falling) or once (debris where a
 * block broke). Use one effects object from one thread. */
typedef struct VtEffects VtEffects;

/* NULL with *error set (free it with vt_free_error) when a definition is broken. */
VtEffects* vt_effects_new(const VtDefinitionFile* files, size_t file_count, const VtPaletteEntry* palette, size_t palette_count,
	uint64_t seed, char** error);
void vt_effects_free(VtEffects* effects);

/* A block that may play ambient effects: its lowest corner (blocks: x, height, z), its palette
 * number, whether the block below it is air (0 or 1), and the way it faces (VT_FACING_*): its
 * effects turn and move with it, like a wall torch's flame. */
typedef struct VtEffectSpot
{
	int32_t x;
	int32_t y;
	int32_t z;
	uint16_t number;
	uint8_t air_below;
	uint8_t facing;
	float height;       /* vertical shift in blocks, before turning */
	uint8_t waterfall;  /* selects the fluid's continuous impact effect instead of its ambient effects */
	float influence;   /* 0..1 local liquid bulk and impact energy */
} VtEffectSpot;

/* Replaces the ambient effects of a chunk column (in sections) with those of its blocks in spots
 * (the blocks vt_terrain_has_ambient_effects names). */
void vt_effects_set_column(VtEffects* effects, int32_t chunk_x, int32_t chunk_z, const VtEffectSpot* spots, size_t count);
/* Moments that play a block's effect once, numbered as content's Trigger::ALL. */
enum
{
	VT_TRIGGER_BREAK = 0, /* the block disappears: broken, or replaced by air */
};

/* The most effect particles of one shape alive at once (crates/effects MOST_PER_SHAPE). */
#define VT_EFFECTS_MOST_PER_SHAPE 1024

/* Plays the effect a block of this palette number at x, y, z (its lowest corner, blocks) plays once at
 * trigger (VT_TRIGGER_BREAK...), if it has one. */
void vt_effects_trigger(VtEffects* effects, uint8_t trigger, int32_t x, int32_t y, int32_t z, uint16_t number);
/* Plays an effect's bursts once in the block whose lowest corner is x, y, z (blocks), in the colors of
 * the block of palette number `number` (0 for none). False when there is no effect with that ID, or it only
 * plays on and on (those play from blocks near the camera). */
bool vt_effects_play(VtEffects* effects, VtText id, double x, double y, double z, uint16_t number);
/* The fluid's contact burst, centered on its actual surface (blocks, y up). */
bool vt_effects_fluid_contact(VtEffects* effects, uint16_t number, double x, double y, double z, float influence);

typedef struct VtEffectsFrame
{
	double camera[3]; /* blocks: x, height, z; ambient effects play near it */
	float wind[2];    /* blocks per second along x and z */
	float seconds;    /* since the last frame */
	double origin[3]; /* blocks: particle positions are written relative to it */
} VtEffectsFrame;

/* The height (blocks) of the top of the ground below a point (blocks: x, height, z). */
typedef double (*VtFloorBelow)(void* context, double x, double y, double z);

/* How many shapes particles take (small voxel models; an emitter without shapes has a single voxel). */
size_t vt_effects_shape_count(const VtEffects* effects);
/* Whether a shape's particles are see-through (smoke): drawn blended rather than solid. */
bool vt_effects_shape_see_through(const VtEffects* effects, size_t shape);
/* One shape's mesh, centered on its middle, in blocks at its voxels' own size (a block's voxel), each vertex
 * with its voxel's color. Free it with vt_mesh_free. */
VtMesh vt_effects_shape_mesh(const VtEffects* effects, size_t shape);

/* Moves the particles a frame on and writes them into texels grouped by shape: shape s fills particles
 * s * per_shape onward (at most per_shape) and counts[s] gets how many it wrote. Each particle is 12 floats
 * (three RGBA texels) in Unreal's axes and centimeters: position relative to the origin and how big its
 * shape's voxels are (in block voxels); sRGB tint (0 to 1) and opacity; the rotation quaternion's x, y and z
 * (w is the positive rest) and glow. counts holds vt_effects_shape_count numbers, texels that many times
 * per_shape * 12 floats. */
void vt_effects_step(VtEffects* effects, const VtEffectsFrame* frame, VtFloorBelow floor, void* context, float* texels,
	size_t per_shape, uint32_t* counts);

#ifdef __cplusplus
}
#endif

"""Creates the editor assets the game needs, then closes the editor.

Run it once (or again to rebuild the assets) with the editor closed:

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor.exe" "$PWD\\VoxelTech.uproject" -ExecutePythonScript="$PWD\\Tools\\assets\\setup_editor_assets.py"

It makes:
- /Game/Terrain/M_VoxelTerrain: solid blocks' faces. Each shows its tile from the
  tile atlas the game builds at runtime (crates/mesher/src/atlases/atlas.rs); near an edge
  shared with a block it blends with (`blends_with`), the neighbor's texture
  creeps across in clumps. Tiles run on seamlessly into neighbors of their kind,
  except where a block with `random_rotation` turns its top or bottom a random quarter.
- /Game/Terrain/M_VoxelDetails: raised details (bumps, moss, pebbles), drawn on a
  thin shell above each face from the details tiles (color, and height in alpha).
- /Game/Terrain/M_VoxelWater: the liquid surface material: animated waves,
  shallow-to-deep color, foam and a soft edge where water meets blocks,
  refraction and reflections.
- /Game/Maps/Terra: a level with sky, sun, clouds and fog, and nothing else.
- /Game/Entities/M_VoxelEntity: the creature material. Creature parts are real voxel
  geometry with each voxel's color in the vertex colors (crates/mesher/src/part.rs).
- /Game/Terrain/M_VoxelLeaves: see-through blocks (leaves). Up close it steps the view
  ray through the block's voxels in the voxel atlas (crates/mesher/src/atlases/voxel_atlas.rs);
  farther away it shows the tile with its gaps (alpha 0) cut out.
- /Game/Terrain/M_VoxelPlant: the plant material (grass, flowers, bamboo). Plants are
  real voxel geometry like creature parts, drawn as instances, swaying in the wind
  more toward their tops.
- /Game/Terrain/M_VoxelGlowModel: models of blocks giving light (a torch): like plants
  but still, with their glowing voxels (vertex alpha 255) shining, flickering as much as
  the block's light does (Flicker, set per block by the game). Solid blocks glow
  in M_VoxelTerrain, from tile texels with alpha below 255 (a lamp's glass).
- /Game/Effects/M_VoxelEffect: effect particles (definitions/effects). One batch per
  shape (a leaf, a chunk, a single voxel); each copy is placed, scaled, turned and tinted
  from its three texels in the particle texture the game fills every frame
  (crates/bridge/src/effects.rs), its voxels keeping their colors (vertex colors). Solid
  particles stay sharp and fade
  by dropping pixels by a noise that changes every frame.
- /Game/Effects/M_VoxelEffectSeeThrough: the same for see-through particles (smoke),
  blended (translucent) instead of solid.
"""

import os
import sys

import unreal

# Plants and leaves sway with the weather's wind (MPC_Weather and RT_WeatherMap):
# run Tools/assets/setup_weather_assets.py first.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from setup_weather_assets import add_wind  # noqa: E402

MATERIAL_FOLDER = "/Game/Terrain"
MATERIAL_NAME = "M_VoxelTerrain"
WATER_NAME = "M_VoxelWater"
ENTITY_MATERIAL_FOLDER = "/Game/Entities"
ENTITY_MATERIAL_NAME = "M_VoxelEntity"
PLANT_MATERIAL_NAME = "M_VoxelPlant"
GLOW_MODEL_MATERIAL_NAME = "M_VoxelGlowModel"
# Glowing voxels (a torch's flame, a lamp's glass) shine this many times their color.
GLOW_STRENGTH = 3.0
EFFECT_MATERIAL_FOLDER = "/Game/Effects"
EFFECT_MATERIAL_NAME = "M_VoxelEffect"
EFFECT_SEE_THROUGH_MATERIAL_NAME = "M_VoxelEffectSeeThrough"
LEAVES_MATERIAL_NAME = "M_VoxelLeaves"
DETAILS_MATERIAL_NAME = "M_VoxelDetails"
MAP_PATH = "/Game/Maps/Terra"
MAP_TEMPLATE = "/Engine/Maps/Templates/Template_Default"

# One HLSL function for every terrain face. Up close (within MarchDistance) it
# steps the view ray through the block's 31-cube of voxels in the voxel atlas
# (a 3D DDA): the first solid voxel gives the color, its face the normal, and the
# distance travelled the pixel depth offset. A ray that leaves the block through
# an open side (the vertex color alpha holds the open sides) is cut out, so
# blocks get real dents, holes and ragged outlines; a ray that reaches a covered
# side stops on it. Farther away it fakes the relief from the tile atlas
# (parallax occlusion mapping), or for see-through blocks samples the tile and
# cuts out its gaps. Shadows use the flat faces (with see-through gaps): rays
# from the light would need their own march. A face's block is the one half a
# block behind it; leaves march from where their face rests without the wind,
# so their voxels sway with it. Unreal's X, Y, Z are the block's x, z and height.
SURFACE_HLSL = """
HitNormal = Normal;
Depth = 0.0;
float3 toPixel = LocalPos - CameraLocal;
float distance = length(toPixel);
float2 tiles = float2(TilesPerRow, TileRows);
float tile = round(TileUV.x);
float2 tileOrigin = float2(fmod(tile, TilesPerRow), floor(tile / TilesPerRow)) / tiles;
float2 tileScale = TileFill / tiles;
float2 dx = ddx(LocalUV) * tileScale;
float2 dy = ddy(LocalUV) * tileScale;
float4 flat = Tiles.SampleGrad(TilesSampler, tileOrigin + saturate(LocalUV) * tileScale, dx, dy);
float flatMask = SeeThrough > 0.5 ? flat.a : 1.0;
#if defined(SHADOW_DEPTH_SHADER) && SHADOW_DEPTH_SHADER
Mask = flatMask;
return flat.rgb;
#endif
if (distance > MarchDistance)
{
    Mask = flatMask;
    if (SeeThrough > 0.5)
    {
        return flat.rgb;
    }
    float3 view = normalize(ViewTS);
    float2 shift = view.xy / max(view.z, 0.5) * ReliefDepth;
    float2 uv = LocalUV;
    float surface = 1.0;
    float height = flat.a;
    for (int step = 0; step < 24 && height < surface; step++)
    {
        surface -= 1.0 / 24.0;
        uv -= shift / 24.0;
        height = Tiles.SampleGrad(TilesSampler, tileOrigin + saturate(uv) * tileScale, dx, dy).a;
    }
    return Tiles.SampleGrad(TilesSampler, tileOrigin + saturate(uv) * tileScale, dx, dy).rgb;
}
float3 d = float3(toPixel.x, toPixel.z, toPixel.y) / distance;
float3 n = float3(Normal.x, Normal.z, Normal.y);
float3 p = float3(LocalPos.x, LocalPos.z, LocalPos.y);
float3 blockMin = floor((p - n * 50.0) / 100.0) * 100.0;
float3 o = clamp((p - blockMin) * (31.0 / 100.0), 0.001, 30.999);
int3 v = int3(floor(o));
int3 stepDir = int3(d.x >= 0.0 ? 1 : -1, d.y >= 0.0 ? 1 : -1, d.z >= 0.0 ? 1 : -1);
float3 tDelta = 1.0 / max(abs(d), 1e-5);
float3 tNext = float3(
    (stepDir.x > 0 ? (v.x + 1 - o.x) : (o.x - v.x)) * tDelta.x,
    (stepDir.y > 0 ? (v.y + 1 - o.y) : (o.y - v.y)) * tDelta.y,
    (stepDir.z > 0 ? (v.z + 1 - o.z) : (o.z - v.z)) * tDelta.z);
int open = (int)round(OpenSides * 255.0);
int slicesPerRow = (int)SlicesPerRow;
int shapeBase = ((int)floor(TileUV.x / 6.0 + 0.01)) * 31;
float3 hitN = n;
float t = 0.0;
float3 color = float3(0.0, 0.0, 0.0);
Mask = 0.0;
for (int i = 0; i < 96; i++)
{
    int slice = shapeBase + v.y;
    float4 voxel = Voxels.Load(int3((slice % slicesPerRow) * 32 + v.x, (slice / slicesPerRow) * 32 + v.z, 0));
    if (voxel.a > 0.5)
    {
        color = voxel.rgb;
        Mask = 1.0;
        break;
    }
    // Step to the next voxel along the nearest boundary. Written per axis: Direct3D 11's compiler
    // cannot assign to a vector element picked by a variable.
    int axis = tNext.x < tNext.y ? (tNext.x < tNext.z ? 0 : 2) : (tNext.y < tNext.z ? 1 : 2);
    float3 pick = float3(axis == 0, axis == 1, axis == 2);
    t = dot(tNext, pick);
    tNext += tDelta * pick;
    v += stepDir * int3(pick);
    hitN = -float3(stepDir) * pick;
    int along = (int)dot(float3(v), pick);
    int stepAlong = (int)dot(float3(stepDir), pick);
    if (along < 0 || along > 30)
    {
        int side = axis * 2 + (stepAlong > 0 ? 0 : 1);
        if ((open >> side) & 1)
        {
            break;
        }
        v = clamp(v, 0, 30);
        slice = shapeBase + v.y;
        color = Voxels.Load(int3((slice % slicesPerRow) * 32 + v.x, (slice / slicesPerRow) * 32 + v.z, 0)).rgb;
        Mask = 1.0;
        break;
    }
}
Depth = t * (100.0 / 31.0);
HitNormal = float3(hitN.x, hitN.z, hitN.y);
return color;
"""


# Shared by the base and details materials: which face's tile a point of a face
# shows. Near an edge with a flush neighbor that blends with this block, the
# neighbor's texture creeps across in clumps a few voxels wide (half and half
# right at the edge), so stone fades into dirt instead of meeting in a line.
# Clumps come from noise on world voxel positions in the face's plane, so both
# sides of an edge agree. Tiles tile seamlessly, so a neighbor's tile sampled at
# this face's position continues its pattern (unturned: only a face's own tile turns).
BLEND_HLSL = """
struct VoxelBlend
{
    float Hash(float2 p)
    {
        p = frac(p * float2(0.1031, 0.1030));
        p += dot(p, p.yx + 33.33);
        return frac((p.x + p.y) * p.x);
    }
    float Noise(float2 p)
    {
        float2 i = floor(p);
        float2 f = p - i;
        float2 s = f * f * (3.0 - 2.0 * f);
        float a = Hash(i), b = Hash(i + float2(1, 0)), c = Hash(i + float2(0, 1)), d = Hash(i + float2(1, 1));
        return lerp(lerp(a, b, s.x), lerp(c, d, s.x), s.y);
    }
    // The tile at uv (0 to 1 on this face): its own, or near an edge a blending neighbor's.
    float Choose(float2 uv, float own, float4 beside, int blends, float2 plane)
    {
        float clump = Noise(floor((plane + uv) * 31.0) / 4.0);
        float4 toEdge = float4(1.0 - uv.x, uv.x, 1.0 - uv.y, uv.y) * (31.0 / 8.0);
        float tile = own;
        float nearest = 2.0;
        for (int i = 0; i < 4; i++)
        {
            bool blends_here = ((blends >> i) & 1) != 0 && beside[i] >= 0.0;
            if (blends_here && clump < 0.5 * (1.0 - toEdge[i]) && toEdge[i] < nearest)
            {
                tile = beside[i];
                nearest = toEdge[i];
            }
        }
        return tile;
    }
    // On one axis, the flush neighbor's tile past this face's high or low edge,
    // `away` faces over (0 when the point is past neither edge).
    float PastEdge(float away, float high, float low)
    {
        if (away == 0.0) { return 0.0; }
        return away > 0.0 ? high : low;
    }
    // The tile of a point of the face's plane (uv 0 to 1 on this face): past
    // an edge a flush neighbor's (-1 where no face continues the surface).
    // Farther (diagonally, or past a neighbor) nothing is known: the ground is
    // taken to go on like `last`, the tile the caller saw before, only where a
    // face continues past each edge crossed; elsewhere it ends (-1).
    float Owner(float2 uv, float own, float4 beside, int blends, float2 plane, float last)
    {
        float2 away = floor(uv);
        if (all(away == 0.0)) { return Choose(uv, own, beside, blends, plane); }
        float pastU = PastEdge(away.x, beside.x, beside.y);
        float pastV = PastEdge(away.y, beside.z, beside.w);
        if (abs(away.x) + abs(away.y) > 1.0) { return min(pastU, pastV) >= 0.0 ? last : -1.0; }
        return away.x != 0.0 ? pastU : pastV;
    }
    // Where uv (0 to 1) falls in a tile of the atlas. Tile numbers arrive as
    // interpolated vertex data, a little off a whole number: rounded first, or
    // 127.99 would read the end of the row before tile 128.
    float2 TileUV(float tile, float2 uv, float tilesPerRow, float tileRows, float fill)
    {
        tile = round(tile);
        float2 tiles = float2(tilesPerRow, tileRows);
        return float2(fmod(tile, tilesPerRow), floor(tile / tilesPerRow)) / tiles + saturate(uv) * (fill / tiles);
    }
    // A faint large-scale tint, so tiled blocks do not repeat every meter.
    float Tint(float2 plane)
    {
        return 0.93 + 0.14 * Noise(plane / 7.0);
    }
    // d turned `turns` quarter turns.
    float2 Turn(float2 d, int turns)
    {
        if (turns == 1) { return float2(-d.y, d.x); }
        if (turns == 2) { return -d; }
        if (turns == 3) { return float2(d.y, -d.x); }
        return d;
    }
};
VoxelBlend blend;
float2 plane = float2(dot(WorldPos, Tangent), dot(WorldPos, Bitangent)) / 100.0 - LocalUV;
float4 beside = float4(BesideU, BesideV);
int blends = (int)round(Blends * 255.0);
"""

# Solid blocks: a flat face showing its tile (or a blending neighbor's near an
# edge). Faces marked to turn (Turns, from blocks with random_rotation) show
# their own tile a random quarter turn around, picked by the block's position.
# Texels with alpha below 255 glow (a lamp's glass): Glow is their emissive color.
BASE_HLSL = BLEND_HLSL + """
float2 scale = TileFill / float2(TilesPerRow, TileRows);
float2 dx = ddx(LocalUV);
float2 dy = ddy(LocalUV);
float2 uv = LocalUV;
float tile = blend.Choose(saturate(LocalUV), TileUV.x, beside, blends, plane);
if (Turns > 0.5 && tile == TileUV.x)
{
    int turns = (int)(blend.Hash(round(plane) + 0.5) * 4.0);
    uv = blend.Turn(uv - 0.5, turns) + 0.5;
    dx = blend.Turn(dx, turns);
    dy = blend.Turn(dy, turns);
}
// Gradients turn with the uv, then scale to the atlas (whose tiles are not square in it).
float4 texel = Tiles.SampleGrad(TilesSampler, blend.TileUV(tile, uv, TilesPerRow, TileRows, TileFill), dx * scale, dy * scale);
Glow = texel.rgb * (1.0 - texel.a) * GlowStrength;
return texel.rgb * blend.Tint(plane);
"""

# Raised details, on a shell quad 8 voxels above each face. Walks the view ray
# down through the shell texel by texel: the first texel whose detail reaches
# the ray is a hit, on its top or on the wall the ray came in through (its
# color, normal, and a pixel depth offset down to it). A ray reaching the face
# is cut out, so the face below shows. A block's details tile holds a pattern
# several blocks wide, laid over the world: each texel reads its place in it
# from its block's position. Texels past the face's edges read the flush
# neighbor's details, so bumps run on across blocks; farther on, the ray
# assumes the ground goes on like the last block it crossed, where flush faces
# continue past every edge it crossed, and finds nothing elsewhere. Past an
# outer edge the shell reaches on by its height (crates/mesher/src/flat.rs),
# empty there, so it meets the shell around the corner. Details fade toward
# DetailDistance and cast no shadows.
DETAILS_HLSL = BLEND_HLSL + """
Mask = 0.0;
Offset = 0.0;
NormalTS = float3(0.0, 0.0, 1.0);
Glow = float3(0.0, 0.0, 0.0);
#if defined(SHADOW_DEPTH_SHADER) && SHADOW_DEPTH_SHADER
return float3(0.0, 0.0, 0.0);
#endif
float fade = saturate((DetailDistance - Depth) / (0.25 * DetailDistance));
float3 view = normalize(ViewTS);
if (fade <= 0.0 || view.z <= 0.0)
{
    return float3(0.0, 0.0, 0.0);
}
// Nearly along the face (a player against a wall sees it from 4 cm outside the shell) the walk below runs out of
// steps before the face; it then shows the last raised texel it crossed instead of cutting the details out.
view.z = max(view.z, 0.001);
float shell = 800.0 / 31.0;
// Texels crossed while the ray drops through the whole shell (drop 0 at the shell, 1 at the face).
float2 dir = -view.xy / view.z * (shell / 100.0) * 31.0;
float2 start = LocalUV * 31.0;
float2 cell = floor(start);
float2 stepDir = float2(dir.x >= 0.0 ? 1.0 : -1.0, dir.y >= 0.0 ? 1.0 : -1.0);
float2 dropDelta = 1.0 / max(abs(dir), 1e-5);
float2 dropNext = float2(dir.x >= 0.0 ? cell.x + 1.0 - start.x : start.x - cell.x,
                         dir.y >= 0.0 ? cell.y + 1.0 - start.y : start.y - cell.y) * dropDelta;
float drop = 0.0;
float3 wall = float3(0.0, 0.0, 1.0);
float2 block = round(plane);
float tile = TileUV.x;
float4 passed = float4(0.0, 0.0, 0.0, 0.0);
bool reachedFace = false;
for (int i = 0; i < 96; i++)
{
    float exitDrop = min(min(dropNext.x, dropNext.y), 1.0);
    tile = blend.Owner((cell + 0.5) / 31.0, TileUV.x, beside, blends, plane, tile);
    if (tile >= 0.0)
    {
        float2 spot = block * 31.0 + cell;
        float2 inPattern = spot - PatternTexels * floor(spot / PatternTexels);
        float2 patternUV = (inPattern + 0.5) / PatternTexels;
        float4 texel = Details.SampleLevel(DetailsSampler, blend.TileUV(tile, patternUV, TilesPerRow, TileRows, TileFill), 0);
        // Alpha packs the height in voxels (0 to 8) times 28 plus a glow level (0 to 27).
        float packed = round(texel.a * 255.0);
        float height = floor(packed / 28.0);
        float detail = height / 8.0 * fade;
        passed = height > 0.0 ? texel : passed;
        if (detail > 1.0 - exitDrop)
        {
            bool onWall = i > 0 && detail >= 1.0 - drop;
            float hitDrop = onWall ? drop : 1.0 - detail;
            Mask = 1.0;
            Offset = hitDrop * shell / view.z;
            NormalTS = onWall ? wall : float3(0.0, 0.0, 1.0);
            float3 color = texel.rgb * blend.Tint(plane + (start + dir * hitDrop) / 31.0 - LocalUV);
            Glow = color * ((packed - height * 28.0) / 27.0) * GlowStrength;
            return color;
        }
    }
    if (exitDrop >= 1.0)
    {
        reachedFace = true;
        break;
    }
    drop = exitDrop;
    if (dropNext.x < dropNext.y)
    {
        dropNext.x += dropDelta.x;
        cell.x += stepDir.x;
        wall = float3(-stepDir.x, 0.0, 0.0);
    }
    else
    {
        dropNext.y += dropDelta.y;
        cell.y += stepDir.y;
        wall = float3(0.0, -stepDir.y, 0.0);
    }
}
if (!reachedFace && passed.a > 0.0)
{
    float packed = round(passed.a * 255.0);
    Mask = 1.0;
    Offset = drop * shell / view.z;
    NormalTS = wall;
    float3 color = passed.rgb * blend.Tint(plane + (start + dir * drop) / 31.0 - LocalUV);
    Glow = color * ((packed - floor(packed / 28.0) * 28.0) / 27.0) * GlowStrength;
    return color;
}
return float3(0.0, 0.0, 0.0);
"""


def blend_inputs(node, edit):
    """Inputs both terrain shaders need for blending: face uv, tile, flush neighbors, blend bits, plane axes."""
    inputs = {}
    inputs["LocalUV"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 300, coordinate_index=0)
    inputs["TileUV"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 380, coordinate_index=1)
    inputs["BesideU"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 460, coordinate_index=2)
    inputs["BesideV"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 540, coordinate_index=3)
    vertex_color = node(unreal.MaterialExpressionVertexColor, -1500, 620)
    inputs["Blends"] = node(unreal.MaterialExpressionComponentMask, -1200, 620, r=True)
    edit.connect_material_expressions(vertex_color, "", inputs["Blends"], "")
    inputs["WorldPos"] = node(unreal.MaterialExpressionWorldPosition, -1200, 700)
    for key, axis, y in [("Tangent", unreal.LinearColor(1, 0, 0, 0), 780), ("Bitangent", unreal.LinearColor(0, 1, 0, 0), 860)]:
        constant = node(unreal.MaterialExpressionConstant3Vector, -1500, y, constant=axis)
        inputs[key] = node(unreal.MaterialExpressionTransform, -1200, y,
                           transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT,
                           transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        edit.connect_material_expressions(constant, "", inputs[key], "")
    return inputs


def tile_inputs(node, texture_name, default_texture):
    """The atlas texture and its layout parameters."""
    inputs = {texture_name: node(unreal.MaterialExpressionTextureObjectParameter, -1200, -400,
                                 parameter_name="Tiles" if texture_name == "Tiles" else texture_name, texture=default_texture)}
    for index, (scalar, value) in enumerate([("TilesPerRow", 16.0), ("TileRows", 8.0), ("TileFill", 31.0 / 32.0)]):
        inputs[scalar] = node(unreal.MaterialExpressionScalarParameter, -1200, -250 + index * 80, parameter_name=scalar, default_value=value)
    return inputs


def material_nodes(material):
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    return edit, node


def create_base_material():
    """Solid blocks' faces: their tile, blended with listed neighbors near shared edges, and a faint tint."""
    path, material = new_material(MATERIAL_NAME)
    edit, node = material_nodes(material)
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    inputs = {**tile_inputs(node, "Tiles", default_texture), **blend_inputs(node, edit)}
    vertex_color = node(unreal.MaterialExpressionVertexColor, -1500, 960)
    inputs["Turns"] = node(unreal.MaterialExpressionComponentMask, -1200, 960, r=False, g=True, b=False, a=False)
    edit.connect_material_expressions(vertex_color, "", inputs["Turns"], "")
    inputs["GlowStrength"] = glow_strength(node)
    color = custom_node(material, BASE_HLSL, "VoxelBase", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -600, 0)
    glow = unreal.CustomOutput()
    glow.set_editor_property("output_name", "Glow")
    glow.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    color.set_editor_property("additional_outputs", [glow])
    edit.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(color, "Glow", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish_material(material, path)


def glow_strength(node):
    """How bright glowing voxels shine, as a multiple of their color (a material parameter, for tuning)."""
    return node(unreal.MaterialExpressionScalarParameter, -1500, 1040, parameter_name="GlowStrength", default_value=GLOW_STRENGTH)


def create_details_material():
    """Raised details on the shells above faces: masked, with a pixel depth offset, per-voxel normals and glow."""
    path, material = new_material(DETAILS_MATERIAL_NAME)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    material.set_editor_property("use_material_attributes", True)
    edit, node = material_nodes(material)
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    inputs = {**tile_inputs(node, "Details", default_texture), **blend_inputs(node, edit)}
    inputs["DetailDistance"] = node(unreal.MaterialExpressionScalarParameter, -1200, 940, parameter_name="DetailDistance", default_value=5000.0)
    inputs["PatternTexels"] = node(unreal.MaterialExpressionScalarParameter, -1500, 940, parameter_name="PatternTexels", default_value=124.0)
    inputs["Depth"] = node(unreal.MaterialExpressionPixelDepth, -1200, 1020)
    inputs["GlowStrength"] = glow_strength(node)
    camera_vector = node(unreal.MaterialExpressionCameraVectorWS, -1500, 1100)
    inputs["ViewTS"] = node(unreal.MaterialExpressionTransform, -1200, 1100,
                            transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                            transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    edit.connect_material_expressions(camera_vector, "", inputs["ViewTS"], "")
    details = custom_node(material, DETAILS_HLSL, "VoxelDetails", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -600, 0)
    outputs = []
    for output_name, output_type in [("Mask", unreal.CustomMaterialOutputType.CMOT_FLOAT1), ("Offset", unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                                     ("NormalTS", unreal.CustomMaterialOutputType.CMOT_FLOAT3), ("Glow", unreal.CustomMaterialOutputType.CMOT_FLOAT3)]:
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", output_name)
        output.set_editor_property("output_type", output_type)
        outputs.append(output)
    details.set_editor_property("additional_outputs", outputs)
    attributes = node(unreal.MaterialExpressionMakeMaterialAttributes, -250, 0)
    for output, pin in [("", "BaseColor"), ("NormalTS", "Normal"), ("Mask", "OpacityMask"), ("Offset", "PixelDepthOffset"), ("Glow", "EmissiveColor")]:
        if not edit.connect_material_expressions(details, output, attributes, pin):
            raise RuntimeError(f"Cannot connect the details material's {output or 'color'} to {pin}")
    edit.connect_material_expressions(node(unreal.MaterialExpressionConstant, -450, 400, r=0.85), "", attributes, "Roughness")
    edit.connect_material_property(attributes, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


def create_terrain_material(name, see_through):
    """A terrain face material: SURFACE_HLSL, masked, with world-space normals and pixel depth offset."""
    path, material = new_material(name)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    material.set_editor_property("tangent_space_normal", False)
    material.set_editor_property("use_material_attributes", True)
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    inputs = {
        "Tiles": node(unreal.MaterialExpressionTextureObjectParameter, -1200, -500, parameter_name="Tiles", texture=default_texture),
        "Voxels": node(unreal.MaterialExpressionTextureObjectParameter, -1200, -350, parameter_name="VoxelAtlas", texture=default_texture),
    }
    scalars = [("TilesPerRow", 16.0), ("TileRows", 8.0), ("TileFill", 31.0 / 32.0), ("ReliefDepth", 15.0 / 31.0),
               ("SlicesPerRow", 64.0), ("MarchDistance", 5000.0)]
    for index, (scalar, value) in enumerate(scalars):
        inputs[scalar] = node(unreal.MaterialExpressionScalarParameter, -1200, -200 + index * 80, parameter_name=scalar, default_value=value)
    inputs["SeeThrough"] = node(unreal.MaterialExpressionConstant, -1200, 300, r=1.0 if see_through else 0.0)
    inputs["LocalUV"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 380, coordinate_index=0)
    inputs["TileUV"] = node(unreal.MaterialExpressionTextureCoordinate, -1200, 460, coordinate_index=1)
    camera_vector = node(unreal.MaterialExpressionCameraVectorWS, -1500, 540)
    inputs["ViewTS"] = node(unreal.MaterialExpressionTransform, -1200, 540,
                            transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                            transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    edit.connect_material_expressions(camera_vector, "", inputs["ViewTS"], "")
    # Leaves march from where their face rests, without the wind's offset, so their voxels sway with it.
    rest = {"world_position_shader_offset": unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS} if see_through else {}
    for key, source_kind, properties, y in [("LocalPos", unreal.MaterialExpressionWorldPosition, rest, 620),
                                            ("CameraLocal", unreal.MaterialExpressionCameraPositionWS, {}, 700)]:
        source = node(source_kind, -1500, y, **properties)
        inputs[key] = node(unreal.MaterialExpressionTransformPosition, -1200, y,
                           transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                           transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)
        edit.connect_material_expressions(source, "", inputs[key], "")
    inputs["Normal"] = node(unreal.MaterialExpressionVertexNormalWS, -1200, 780)
    vertex_color = node(unreal.MaterialExpressionVertexColor, -1500, 860)
    inputs["OpenSides"] = node(unreal.MaterialExpressionComponentMask, -1200, 860, r=True, g=False, b=False, a=False)
    edit.connect_material_expressions(vertex_color, "A", inputs["OpenSides"], "")

    surface = custom_node(material, SURFACE_HLSL, "VoxelSurface", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -700, 0)
    outputs = []
    for output_name, output_type in [("Mask", unreal.CustomMaterialOutputType.CMOT_FLOAT1), ("Depth", unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                                     ("HitNormal", unreal.CustomMaterialOutputType.CMOT_FLOAT3)]:
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", output_name)
        output.set_editor_property("output_type", output_type)
        outputs.append(output)
    surface.set_editor_property("additional_outputs", outputs)
    # One Make Material Attributes node carries every output: Python has no pixel depth offset property.
    attributes = node(unreal.MaterialExpressionMakeMaterialAttributes, -300, 0)
    for output, pin in [("", "BaseColor"), ("HitNormal", "Normal"), ("Mask", "OpacityMask"), ("Depth", "PixelDepthOffset")]:
        edit.connect_material_expressions(surface, output, attributes, pin)
    edit.connect_material_expressions(node(unreal.MaterialExpressionConstant, -500, 400, r=0.85), "", attributes, "Roughness")
    if see_through:
        # Leaves rustle in the wind, much less than plants.
        wind = add_wind(material, node(unreal.MaterialExpressionConstant, -1200, 1000, r=1.0), 0.25, -700, 1000)
        edit.connect_material_expressions(wind, "", attributes, "WorldPositionOffset")
    edit.connect_material_property(attributes, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


def new_material(name, folder=MATERIAL_FOLDER):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = f"{folder}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return path, tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())


def finish_material(material, path):
    edit = unreal.MaterialEditingLibrary
    roughness = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 500)
    roughness.set_editor_property("r", 0.85)
    edit.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


def custom_node(material, code, description, output_type, inputs, x, y):
    """A custom HLSL node with one pin per input (name to source expression), connected."""
    edit = unreal.MaterialEditingLibrary
    node = edit.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("description", description)
    node.set_editor_property("output_type", output_type)
    node.set_editor_property("inputs", [custom_input(name) for name in inputs])
    for name, source in inputs.items():
        edit.connect_material_expressions(source, "", node, name)
    return node


# Wave normals from a few sines moving across the water, in meters.
WAVES_HLSL = """
float2 p = WorldPos.xy / 100.0;
float t = Time;
float2 slope = 0.10 * float2(cos(p.x * 1.1 + t * 0.9), cos(p.y * 0.9 + t * 0.7));
slope += 0.05 * float2(cos(p.x * 2.7 - p.y * 1.9 + t * 1.6), cos(p.y * 2.3 + p.x * 1.4 - t * 1.3));
slope += 0.025 * float2(cos(p.x * 6.1 + p.y * 4.7 + t * 2.4), cos(p.y * 5.3 - p.x * 3.9 + t * 2.1));
return normalize(float3(-slope.x, -slope.y, 1.0));
"""


def create_water_material():
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = f"{MATERIAL_FOLDER}/{WATER_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = tools.create_asset(WATER_NAME, MATERIAL_FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for name, value in properties.items():
            expression.set_editor_property(name, value)
        return expression

    def connect(source, target, pin):
        edit.connect_material_expressions(source, "", target, pin)

    # How deep the view ray runs through the water (0 at the shore, 1 deep), and a thin band at contact for foam.
    deep = node(unreal.MaterialExpressionDepthFade, -900, -200, fade_distance_default=600.0)
    shore = node(unreal.MaterialExpressionDepthFade, -900, 50, fade_distance_default=35.0)
    foam = node(unreal.MaterialExpressionOneMinus, -700, 50)
    connect(shore, foam, "")

    shallow_color = node(unreal.MaterialExpressionConstant3Vector, -900, -450, constant=unreal.LinearColor(0.12, 0.5, 0.58, 1.0))
    deep_color = node(unreal.MaterialExpressionConstant3Vector, -900, -350, constant=unreal.LinearColor(0.01, 0.07, 0.17, 1.0))
    water_color = node(unreal.MaterialExpressionLinearInterpolate, -600, -400)
    connect(shallow_color, water_color, "A")
    connect(deep_color, water_color, "B")
    connect(deep, water_color, "Alpha")
    white = node(unreal.MaterialExpressionConstant3Vector, -600, -250, constant=unreal.LinearColor(0.9, 0.95, 1.0, 1.0))
    color = node(unreal.MaterialExpressionLinearInterpolate, -350, -350)
    connect(water_color, color, "A")
    connect(white, color, "B")
    connect(foam, color, "Alpha")
    edit.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)

    clear = node(unreal.MaterialExpressionConstant, -700, 250, r=0.45)
    murky = node(unreal.MaterialExpressionConstant, -700, 330, r=0.93)
    see_through = node(unreal.MaterialExpressionLinearInterpolate, -500, 250)
    connect(clear, see_through, "A")
    connect(murky, see_through, "B")
    connect(deep, see_through, "Alpha")
    opacity = node(unreal.MaterialExpressionMax, -300, 250)
    connect(see_through, opacity, "A")
    connect(foam, opacity, "B")
    edit.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)

    world_position = node(unreal.MaterialExpressionWorldPosition, -900, 500)
    time = node(unreal.MaterialExpressionTime, -900, 600)
    waves = node(unreal.MaterialExpressionCustom, -500, 520, code=WAVES_HLSL, description="Waves",
                 output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                 inputs=[custom_input("WorldPos"), custom_input("Time")])
    connect(world_position, waves, "WorldPos")
    connect(time, waves, "Time")
    edit.connect_material_property(waves, "", unreal.MaterialProperty.MP_NORMAL)

    for value, prop, y in [(0.04, unreal.MaterialProperty.MP_ROUGHNESS, 700), (0.9, unreal.MaterialProperty.MP_SPECULAR, 780), (1.33, unreal.MaterialProperty.MP_REFRACTION, 860)]:
        edit.connect_material_property(node(unreal.MaterialExpressionConstant, -300, y, r=value), "", prop)

    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


def create_entity_material():
    """Vertex colors arrive as sRGB bytes, and the material works in linear color. Vertex alpha below 255 glows
    (a wearable's glow colors): emissive is the color times (1 - alpha) times GLOW_STRENGTH, like blocks."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = f"{ENTITY_MATERIAL_FOLDER}/{ENTITY_MATERIAL_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = tools.create_asset(ENTITY_MATERIAL_NAME, ENTITY_MATERIAL_FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    edit = unreal.MaterialEditingLibrary
    vertex_color = edit.create_material_expression(material, unreal.MaterialExpressionVertexColor, -600, 0)
    to_linear = edit.create_material_expression(material, unreal.MaterialExpressionPower, -300, 0)
    to_linear.set_editor_property("const_exponent", 2.2)
    edit.connect_material_expressions(vertex_color, "", to_linear, "Base")
    edit.connect_material_property(to_linear, "", unreal.MaterialProperty.MP_BASE_COLOR)
    dimness = edit.create_material_expression(material, unreal.MaterialExpressionOneMinus, -300, 350)
    edit.connect_material_expressions(vertex_color, "A", dimness, "")
    shine = edit.create_material_expression(material, unreal.MaterialExpressionMultiply, -150, 300)
    edit.connect_material_expressions(to_linear, "", shine, "A")
    edit.connect_material_expressions(dimness, "", shine, "B")
    glow = edit.create_material_expression(material, unreal.MaterialExpressionMultiply, 0, 300)
    glow.set_editor_property("const_b", GLOW_STRENGTH)
    edit.connect_material_expressions(shine, "", glow, "A")
    edit.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    roughness = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 200)
    roughness.set_editor_property("r", 0.8)
    edit.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


# How far a plant vertex may move in the wind: nothing at the plant's foot, most
# at its top (local height 0 to 100 cm). The wind itself is `add_wind`.
PLANT_BEND_HLSL = """
float bend = saturate(LocalPos.z / 100.0);
return bend * bend;
"""


def create_plant_material():
    """Like the creature material (vertex colors as sRGB bytes), plus wind, for instanced plants."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = f"{MATERIAL_FOLDER}/{PLANT_MATERIAL_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = tools.create_asset(PLANT_MATERIAL_NAME, MATERIAL_FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("used_with_instanced_static_meshes", True)
    edit = unreal.MaterialEditingLibrary
    vertex_color = edit.create_material_expression(material, unreal.MaterialExpressionVertexColor, -600, 0)
    to_linear = edit.create_material_expression(material, unreal.MaterialExpressionPower, -300, 0)
    to_linear.set_editor_property("const_exponent", 2.2)
    edit.connect_material_expressions(vertex_color, "", to_linear, "Base")
    edit.connect_material_property(to_linear, "", unreal.MaterialProperty.MP_BASE_COLOR)
    roughness = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 200)
    roughness.set_editor_property("r", 0.85)
    edit.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    local_position = edit.create_material_expression(material, unreal.MaterialExpressionPreSkinnedPosition, -1500, 400)
    bend = custom_node(material, PLANT_BEND_HLSL, "Bend", unreal.CustomMaterialOutputType.CMOT_FLOAT1, {"LocalPos": local_position}, -1200, 400)
    wind = add_wind(material, bend, 1.0)
    edit.connect_material_property(wind, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


# How bright a flame is now, from 1 - Flicker to 1: the same formula as FlameBrightness in
# Source/VoxelTech/Private/Effects/VoxelEffectsSubsystem.cpp, so a torch's flame and its light dim
# together. BlockPos is the model's origin (its block's bottom middle); its column sets the phase.
FLICKER_HLSL = """
uint2 column = (uint2)(int2)floor(BlockPos.xy / 100.0);
float phase = (float)(((column.x * 73856093u) ^ (column.y * 19349663u)) & 1023u) / 1024.0 * 6.2831853;
float wave = 0.5 + 0.25 * sin(Time * 9.1 + phase) + 0.15 * sin(Time * 15.7 + phase * 2.3) + 0.1 * sin(Time * 27.3 + phase * 4.1);
return 1.0 - Flicker * wave;
"""


def create_glow_model_material():
    """Models of blocks giving light (a torch): vertex colors like plants, without wind, and voxels
    with vertex alpha 255 shine (emissive), flickering as much as the block's light (Flicker)."""
    path, material = new_material(GLOW_MODEL_MATERIAL_NAME)
    material.set_editor_property("used_with_instanced_static_meshes", True)
    edit, node = material_nodes(material)
    vertex_color = node(unreal.MaterialExpressionVertexColor, -900, 0)
    to_linear = node(unreal.MaterialExpressionPower, -600, 0, const_exponent=2.2)
    edit.connect_material_expressions(vertex_color, "", to_linear, "Base")
    edit.connect_material_property(to_linear, "", unreal.MaterialProperty.MP_BASE_COLOR)
    shine = node(unreal.MaterialExpressionMultiply, -300, 150)
    edit.connect_material_expressions(to_linear, "", shine, "A")
    edit.connect_material_expressions(vertex_color, "A", shine, "B")
    glow = node(unreal.MaterialExpressionMultiply, -150, 150)
    edit.connect_material_expressions(shine, "", glow, "A")
    edit.connect_material_expressions(glow_strength(node), "", glow, "B")
    emissive = node(unreal.MaterialExpressionMultiply, 0, 150)
    edit.connect_material_expressions(glow, "", emissive, "A")
    edit.connect_material_expressions(flicker(material, node), "", emissive, "B")
    edit.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish_material(material, path)


def flicker(material, node):
    """The flame's brightness now (FLICKER_HLSL), from its instance's block and the Flicker parameter."""
    origin = node(unreal.MaterialExpressionConstant3Vector, -1200, 400, constant=unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
    block = node(unreal.MaterialExpressionTransformPosition, -900, 400,
                 transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL,
                 transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    unreal.MaterialEditingLibrary.connect_material_expressions(origin, "", block, "")
    inputs = {
        "BlockPos": block,
        "Time": node(unreal.MaterialExpressionTime, -900, 550),
        "Flicker": node(unreal.MaterialExpressionScalarParameter, -900, 650, parameter_name="Flicker", default_value=0.0),
    }
    return custom_node(material, FLICKER_HLSL, "Flicker", unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -600, 400)


# Effect particles: crates/bridge/src/effects.rs writes three texels per particle, 64 particles per row
# (AVoxelEffectsActor): place relative to the actor and size, sRGB color and opacity, the rotation
# quaternion's x, y, z (w is the positive rest) and glow. Each copy of a shape carries its particle's column and
# row in UV0 (small whole numbers, exact in the mesh's 16-bit UVs).
PARTICLE_TEXELS_HLSL = """
int2 at = int2((int)round(Cell.x) * 3, (int)round(Cell.y));
"""

# Vertex shader: moves a vertex of the particle's shape (LocalPos, centimeters at the shape's own voxel size) to its
# particle, scaled (how big its voxels are, in block voxels) and turned.
PARTICLE_PLACE_HLSL = PARTICLE_TEXELS_HLSL + """
float4 place = Particles.Load(int3(at, 0));
float4 turn = Particles.Load(int3(at + int2(2, 0), 0));
float3 q = turn.xyz;
float w = sqrt(saturate(1.0 - dot(q, q)));
float3 corner = LocalPos * place.w;
float3 turned = corner + 2.0 * cross(q, cross(q, corner) + w * corner);
TurnedNormal = Normal + 2.0 * cross(q, cross(q, Normal) + w * Normal);
return place.xyz + turned - LocalPos;
"""

# Pixel shader: the particle's linear color (its shape's voxel color, Voxel, tinted by the particle's), its glow,
# and how see-through it is: Opacity for the blended material (smoke), Mask for the solid one, where a fading
# particle keeps fewer of its pixels, picked by a noise that changes every frame (above 0.5 keeps the pixel).
PARTICLE_LOOK_HLSL = PARTICLE_TEXELS_HLSL + """
float4 look = Particles.Load(int3(at + int2(1, 0), 0));
Opacity = look.a;
Mask = look.a + 0.5 - InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8);
Glow = Particles.Load(int3(at + int2(2, 0), 0)).a;
return pow(look.rgb, 2.2) * pow(Voxel.rgb, 2.2);
"""


def custom_outputs(node, outputs):
    """Adds named outputs (name to output type) to a custom node."""
    pins = []
    for name, output_type in outputs.items():
        pin = unreal.CustomOutput()
        pin.set_editor_property("output_name", name)
        pin.set_editor_property("output_type", output_type)
        pins.append(pin)
    node.set_editor_property("additional_outputs", pins)


def create_effect_material(name, see_through):
    """Effect particles: copies of a shape placed, turned and tinted from the particle texture; glow is emissive.
    Solid ones fade by dropping pixels by a noise (masked), so they never need sorting; see-through ones (smoke)
    are blended (translucent), lit by the translucency volume."""
    path, material = new_material(name, EFFECT_MATERIAL_FOLDER)
    if see_through:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        material.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    else:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
        material.set_editor_property("two_sided", True)
        material.set_editor_property("opacity_mask_clip_value", 0.5)
        # Particles move in the vertex shader with no motion vectors: tell temporal anti-aliasing not to smear them.
        material.set_editor_property("has_pixel_animation", True)
    material.set_editor_property("tangent_space_normal", False)
    edit, node = material_nodes(material)
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    particles = node(unreal.MaterialExpressionTextureObjectParameter, -1500, 0, parameter_name="Particles", texture=default_texture)
    cell = node(unreal.MaterialExpressionTextureCoordinate, -1400, 150, coordinate_index=0)
    place_inputs = {
        "Particles": particles,
        "Cell": cell,
        "LocalPos": node(unreal.MaterialExpressionPreSkinnedPosition, -1400, 300),
        "Normal": node(unreal.MaterialExpressionPreSkinnedNormal, -1400, 400),
    }
    place = custom_node(material, PARTICLE_PLACE_HLSL, "ParticlePlace", unreal.CustomMaterialOutputType.CMOT_FLOAT3, place_inputs, -900, 300)
    custom_outputs(place, {"TurnedNormal": unreal.CustomMaterialOutputType.CMOT_FLOAT3})
    edit.connect_material_property(place, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    normal = node(unreal.MaterialExpressionVertexInterpolator, -500, 400)
    edit.connect_material_expressions(place, "TurnedNormal", normal, "")
    edit.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    look = custom_node(material, PARTICLE_LOOK_HLSL, "ParticleLook", unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                       {"Particles": particles, "Cell": cell, "Voxel": node(unreal.MaterialExpressionVertexColor, -1400, -150)}, -900, 0)
    custom_outputs(look, {"Mask": unreal.CustomMaterialOutputType.CMOT_FLOAT1, "Opacity": unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                          "Glow": unreal.CustomMaterialOutputType.CMOT_FLOAT1})
    edit.connect_material_property(look, "", unreal.MaterialProperty.MP_BASE_COLOR)
    emissive = node(unreal.MaterialExpressionMultiply, -500, 100)
    edit.connect_material_expressions(look, "", emissive, "A")
    edit.connect_material_expressions(look, "Glow", emissive, "B")
    edit.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if see_through:
        edit.connect_material_property(look, "Opacity", unreal.MaterialProperty.MP_OPACITY)
    else:
        edit.connect_material_property(look, "Mask", unreal.MaterialProperty.MP_OPACITY_MASK)
    finish_material(material, path)


def custom_input(name):
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", name)
    return pin


def create_map():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.log(f"{MAP_PATH} already exists, kept as is")
        return
    levels.new_level_from_template(MAP_PATH, MAP_TEMPLATE)
    # Keep the sky, sun, clouds and fog. The template's floor and player start would sit inside the terrain.
    for actor in actors.get_all_level_actors():
        if isinstance(actor, (unreal.StaticMeshActor, unreal.PlayerStart)):
            actors.destroy_actor(actor)
    levels.save_current_level()
    unreal.log(f"Created {MAP_PATH}")


# Every step, by name. Pass names after the script path (-script="...setup_editor_assets.py entity") to run only
# those, such as the creature material after changing it; with none, every step runs.
STEPS = {
    "base": create_base_material,
    "details": create_details_material,
    "leaves": lambda: create_terrain_material(LEAVES_MATERIAL_NAME, see_through=True),
    "water": create_water_material,
    "entity": create_entity_material,
    "plant": create_plant_material,
    "glow_model": create_glow_model_material,
    "effect": lambda: create_effect_material(EFFECT_MATERIAL_NAME, see_through=False),
    "effect_see_through": lambda: create_effect_material(EFFECT_SEE_THROUGH_MATERIAL_NAME, see_through=True),
    "map": create_map,
}

try:
    only = [name for name in sys.argv[1:] if name in STEPS]
    for name, step in STEPS.items():
        if not only or name in only:
            step()
finally:
    unreal.SystemLibrary.quit_editor()

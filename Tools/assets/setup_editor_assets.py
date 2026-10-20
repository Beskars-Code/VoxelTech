"""Creates the editor assets the game needs, then closes the editor.

Run it once (or again to rebuild the assets) with the editor closed:

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor.exe" "$PWD\\VoxelTech.uproject" -ExecutePythonScript="$PWD\\Tools\\assets\\setup_editor_assets.py"

It makes:
- /Game/Terrain/M_VoxelTerrain: solid blocks' faces. Each shows its tile from the
  tile atlas the game builds at runtime (crates/mesher/src/atlases/atlas.rs); near an edge
  shared with a block it blends with (`blends_with`), the neighbor's texture
  creeps across in clumps. Tiles run on seamlessly into neighbors of their kind,
  except where a block with `random_rotation` turns its top or bottom a random quarter.
- /Game/Terrain/M_VoxelDetails: raised details (bumps, moss, pebbles), drawn in a
  thin volume over each face (a shell above it, skirts along its open edges) from
  the details tiles (color, and height in alpha).
- /Game/Terrain/M_VoxelWater: the liquid surface material, unlit and translucent: all its color is its own
  (run setup_lighting_assets.py first: it reads the sky's light from MPC_Light). Animated waves, the scene behind
  it refracted and tinted by the water's depth, screen-space reflections (the sky atmosphere's own luminance where
  nothing on screen is reflected), Schlick's Fresnel mixing them, the light's glint and foam at the shore.
- /Game/Maps/Terra: a level with sky, sun, clouds and fog, and nothing else.
- /Game/Entities/M_VoxelEntity: the creature material. Creature parts are real voxel
  geometry with each voxel's color in the vertex colors (crates/mesher/src/part.rs).
- /Game/Terrain/M_VoxelLeaves: see-through blocks (leaves). Up close it steps the view
  ray through the block's voxels in the voxel atlas (crates/mesher/src/atlases/voxel_atlas.rs);
  farther away it shows the tile with its gaps (alpha 0) cut out. Connected edges extend
  the relief's interior samples to their neighbors in both paths; exposed edges stay ragged.
- /Game/Terrain/M_VoxelPlant: the plant material (grass, flowers, bamboo). Plants are
  real voxel geometry like creature parts, drawn as instances, swaying in the wind
  more toward their tops.
- /Game/Terrain/M_VoxelGlowModel: models of blocks giving light (a torch): like plants
  but still, with their glowing voxels (vertex alpha 255) shining, flickering as much as
  the block's light `flicker` says (Flicker, set per block by the game). The light the block
  gives (the voxel lighting's) stays steady. Solid blocks glow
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
from pathlib import Path

import unreal

# Plants and leaves sway with the weather's wind (MPC_Weather and RT_WeatherMap):
# run Tools/assets/setup_weather_assets.py first.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import light_collection  # noqa: E402
from setup_weather_assets import add_wind  # noqa: E402
from tile_atlas import GLOW_STRENGTH, TILE_ATLAS_HLSL, tile_inputs  # noqa: E402

SHADER_FOLDER = Path(__file__).parent / "shaders"
SURFACE_LIBRARY = (SHADER_FOLDER / "surface.hlsl").read_text(encoding="utf-8").replace("/* VOXEL_TILE_ATLAS */", TILE_ATLAS_HLSL)
CONNECTION_LIBRARY = (SHADER_FOLDER / "connections.hlsl").read_text(encoding="utf-8")
COVERAGE_LIBRARY = (SHADER_FOLDER / "coverage.hlsl").read_text(encoding="utf-8")
WATER_LIBRARY = (SHADER_FOLDER / "water.hlsl").read_text(encoding="utf-8")
WATER_SCREEN_LIBRARY = (SHADER_FOLDER / "water_screen.hlsl").read_text(encoding="utf-8")
NEAR_COVERAGE = COVERAGE_LIBRARY + """
VoxelCoverage coverage;
return coverage.Near(Mask, MaskSampler, WorldPos, Bounds, Enabled);
"""
NEAR_WATER_COVERAGE = COVERAGE_LIBRARY + """
VoxelCoverage coverage;
float keep = coverage.Near(Mask, MaskSampler, WorldPos, Bounds, Enabled);
clip(keep - 0.5);
return keep;
"""

MATERIAL_FOLDER = "/Game/Terrain"
MATERIAL_NAME = "M_VoxelTerrain"
WATER_NAME = "M_VoxelWater"
ENTITY_MATERIAL_FOLDER = "/Game/Entities"
ENTITY_MATERIAL_NAME = "M_VoxelEntity"
PLANT_MATERIAL_NAME = "M_VoxelPlant"
GLOW_MODEL_MATERIAL_NAME = "M_VoxelGlowModel"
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
# cuts out its gaps. The sun's and the moon's shadows are the voxel lighting's: it
# traces its own rays through the blocks and their coarse shapes (docs/lighting.md),
# not through these faces. A face's block is the one half a
# block behind it; leaves march from where their face rests without the wind,
# so their voxels sway with it. Unreal's X, Y, Z are the block's x, z and height.
# Cutout vertex green carries the model's relief depth and blue its same-family contact
# sides, so only the carved edge band touching another block is extended into the join.
# Surface is how the face's texel takes light (roughness, specular, metallic),
# from the surface atlas laid out like the tiles.
SURFACE_HLSL = CONNECTION_LIBRARY + """
HitNormal = Normal;
Depth = 0.0;
VoxelConnections connections;
connections.Init(ConnectionDepth, Contacts);
float3 n = float3(Normal.x, Normal.z, Normal.y);
float2 sampleUV = connections.UV(LocalUV, n);
float3 toPixel = LocalPos - CameraLocal;
float distance = length(toPixel);
float2 tiles = float2(TilesPerRow, TileRows);
float tile = round(TileUV.x);
float2 tileOrigin = float2(fmod(tile, TilesPerRow), floor(tile / TilesPerRow)) / tiles;
float2 tileScale = TileFill / tiles;
float2 dx = ddx(LocalUV) * tileScale;
float2 dy = ddy(LocalUV) * tileScale;
float4 flat = Tiles.SampleGrad(TilesSampler, tileOrigin + sampleUV * tileScale, dx, dy);
Surface = Surfaces.SampleGrad(SurfacesSampler, tileOrigin + sampleUV * tileScale, dx, dy).rgb;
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
    int3 sampleVoxel = connections.Voxel(v);
    int slice = shapeBase + sampleVoxel.y;
    float4 voxel = Voxels.Load(int3((slice % slicesPerRow) * 32 + sampleVoxel.x, (slice / slicesPerRow) * 32 + sampleVoxel.z, 0));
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
        sampleVoxel = connections.Voxel(v);
        slice = shapeBase + sampleVoxel.y;
        color = Voxels.Load(int3((slice % slicesPerRow) * 32 + sampleVoxel.x, (slice / slicesPerRow) * 32 + sampleVoxel.z, 0)).rgb;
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
BLEND_HLSL = SURFACE_LIBRARY + """
VoxelBlend blend;
float2 plane = float2(dot(WorldPos, Tangent), dot(WorldPos, Bitangent)) / 100.0 - LocalUV;
float4 beside = float4(BesideU, BesideV);
int blends = (int)round(Blends * 255.0);
// Which plane of faces this face lies in, along its normal, in blocks.
float layer = round(dot(WorldPos, cross(Tangent, Bitangent)) / 100.0);
"""

# Solid blocks: a flat face showing its tile (or a blending neighbor's near an
# edge). Faces marked to turn (Turns, from blocks with random_rotation) show
# their own tile a random quarter turn around, picked by the block's position.
# Texels with alpha below 255 glow (a lamp's glass): Glow is their emissive color.
# Surface is how the texel's voxel takes light (roughness, specular, metallic),
# from the surface atlas laid out like the tiles (the blocks' `surface`), whose
# alpha holds its facets: NormalTS tilts each voxel's face by them, fading into
# extra roughness where voxels get smaller than a pixel.
BASE_HLSL = BLEND_HLSL + """
return blend.SampleBase(Tiles, TilesSampler, Surfaces, SurfacesSampler, FluidAppearance, FluidAppearanceSampler, LocalUV, ddx(LocalUV), ddy(LocalUV),
                        TileUV.x, beside, blends, Turns, plane, layer, TilesPerRow, TileRows, TileFill,
                        GlowStrength, Time, Glow, Surface, NormalTS);
"""

# Raised details, in a closed volume over each face: a shell quad 8 voxels
# above it, and a skirt down to the face along each edge its block is open
# past (crates/mesher/src/flat.rs), so a ray coming in low from the side (a
# block standing alone, a ledge) is drawn too. Walks the view ray down through
# the volume texel by texel, from where it came in (the vertex color's blue:
# 0 on the shell, 1 at the bottom of a skirt): the first texel whose detail
# reaches the ray is a hit, on its top or on the wall the ray came in through
# (its color, normal, and a pixel depth offset down to it). A ray reaching the
# face, or leaving past an open edge, is cut out, so what lies behind shows. A
# block's details tile holds a pattern several blocks wide, laid over the
# world: each texel reads its place in it from its block's position. Texels
# past the face's edges read the flush neighbor's details, so bumps run on
# across blocks; farther on, the ray assumes the ground goes on like the last
# block it crossed, where flush faces continue past every edge it crossed, and
# finds nothing elsewhere. Details fade toward DetailDistance and cast no
# shadows. Surface is how the hit detail takes light (roughness, specular,
# metallic), from DetailsSurfaces, laid out like the details atlas; a detail's
# top tilts by its facets (that atlas's alpha) like a face's voxel.
# DetailsDebug (voxel.Terrain.DetailsDebug) 1 tints what the shell drew
# green, what a skirt drew red and what a walk out of steps drew magenta; 2
# draws nothing through skirts, as before they existed.
DETAILS_HLSL = BLEND_HLSL + """
Mask = 0.0;
Offset = 0.0;
NormalTS = float3(0.0, 0.0, 1.0);
Glow = float3(0.0, 0.0, 0.0);
Surface = float3(0.9, 0.35, 0.0);
#if defined(SHADOW_DEPTH_SHADER) && SHADOW_DEPTH_SHADER
return float3(0.0, 0.0, 0.0);
#endif
float fade = saturate((DetailDistance - Depth) / (0.25 * DetailDistance));
float sharp = blend.FacetSharpness(LocalUV);
float3 view = normalize(ViewTS);
// How deep in the volume the ray came in: 0 through the shell, up to 1 through a skirt's lowest edge.
float entry = Entry;
if (fade <= 0.0 || view.z <= 0.0 || (DetailsDebug > 1.5 && entry > 0.0))
{
    return float3(0.0, 0.0, 0.0);
}
// Nearly along the face (a player against a wall sees it from 4 cm outside the shell) the walk below runs out of
// steps before the face; it then shows the last raised texel it crossed instead of cutting the details out.
view.z = max(view.z, 0.001);
float shell = 800.0 / 31.0;
// Texels crossed while the ray drops through the whole shell (drop 0 at the shell, 1 at the face).
float2 dir = -view.xy / view.z * (shell / 100.0) * 31.0;
// Where the ray crossed the shell's plane: here on the shell, outside the face for a skirt.
float2 origin = LocalUV * 31.0 - dir * entry;
// A skirt's walk starts a hair before it, outside the edge it stands on, so the ray comes in through that texel's wall.
float drop = entry > 0.0 ? max(entry - 0.01 / max(length(dir), 1e-3), 0.0) : 0.0;
float2 start = origin + dir * drop;
float2 cell = floor(start);
float2 stepDir = float2(dir.x >= 0.0 ? 1.0 : -1.0, dir.y >= 0.0 ? 1.0 : -1.0);
float2 dropDelta = 1.0 / max(abs(dir), 1e-5);
float2 dropNext = drop + float2(dir.x >= 0.0 ? cell.x + 1.0 - start.x : start.x - cell.x,
                                dir.y >= 0.0 ? cell.y + 1.0 - start.y : start.y - cell.y) * dropDelta;
float3 wall = float3(0.0, 0.0, 1.0);
float2 block = round(plane);
float tile = TileUV.x;
float4 passed = float4(0.0, 0.0, 0.0, 0.0);
float2 passedAt = float2(0.0, 0.0);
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
        float2 atlasUV = blend.TileUV(tile, patternUV, TilesPerRow, TileRows, TileFill);
        float4 texel = Details.SampleLevel(DetailsSampler, atlasUV, 0);
        // Alpha packs the height in voxels (0 to 8) times 28 plus a glow level (0 to 27).
        float packed = round(texel.a * 255.0);
        float height = floor(packed / 28.0);
        float detail = height / 8.0 * fade;
        passed = height > 0.0 ? texel : passed;
        passedAt = height > 0.0 ? atlasUV : passedAt;
        if (detail > 1.0 - exitDrop)
        {
            bool onWall = i > 0 && detail >= 1.0 - drop;
            float hitDrop = onWall ? drop : 1.0 - detail;
            Mask = 1.0;
            Offset = (hitDrop - entry) * shell / view.z;
            float4 surface = DetailsSurfaces.SampleLevel(DetailsSurfacesSampler, atlasUV, 0);
            // A detail's top tilts by its facets like a face's voxel; its walls stay straight.
            NormalTS = onWall ? wall : blend.Facet(spot, layer, surface.a * sharp);
            Surface = float3(saturate(surface.r + surface.a * (1.0 - sharp) * 0.2), surface.g, surface.b);
            float3 color = texel.rgb * blend.Tint(plane + (origin + dir * hitDrop) / 31.0 - LocalUV);
            Glow = color * ((packed - height * 28.0) / 27.0) * GlowStrength;
            if (DetailsDebug > 0.5)
            {
                float3 tint = entry > 0.0 ? float3(1.0, 0.1, 0.1) : float3(0.1, 1.0, 0.1);
                color = lerp(color, tint, 0.7);
                Glow = tint * 0.2 * GlowStrength;
            }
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
// Only while the walk is still over a face: past an open edge there is nothing to stand in for.
if (!reachedFace && passed.a > 0.0 && tile >= 0.0)
{
    float packed = round(passed.a * 255.0);
    Mask = 1.0;
    Offset = (drop - entry) * shell / view.z;
    NormalTS = wall;
    Surface = DetailsSurfaces.SampleLevel(DetailsSurfacesSampler, passedAt, 0).rgb;
    float3 color = passed.rgb * blend.Tint(plane + (origin + dir * drop) / 31.0 - LocalUV);
    Glow = color * ((packed - floor(packed / 28.0) * 28.0) / 27.0) * GlowStrength;
    if (DetailsDebug > 0.5)
    {
        color = lerp(color, float3(1.0, 0.1, 1.0), 0.7);
        Glow = float3(1.0, 0.1, 1.0) * 0.2 * GlowStrength;
    }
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


def material_nodes(material):
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    return edit, node


def near_coverage(material, node, clip_pixel=False):
    """The near half of the same world-anchored ownership test far terrain uses."""
    collection = unreal.load_asset("/Game/Horizon/MPC_Horizon")
    if not collection:
        raise RuntimeError("Create MPC_Horizon with setup_horizon_assets.py before the near terrain materials")
    inputs = {
        "WorldPos": node(unreal.MaterialExpressionWorldPosition, -1700, 1250,
                         world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS),
        "Mask": node(unreal.MaterialExpressionTextureObjectParameter, -1700, 1330, parameter_name="DetailedCoverage",
                     texture=unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")),
        "Bounds": node(unreal.MaterialExpressionCollectionParameter, -1700, 1410, collection=collection, parameter_name="CoverageBounds"),
        "Enabled": node(unreal.MaterialExpressionCollectionParameter, -1700, 1490, collection=collection, parameter_name="HorizonEnabled"),
    }
    code = NEAR_WATER_COVERAGE if clip_pixel else NEAR_COVERAGE
    return custom_node(material, code, "VoxelNearCoverage", unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -800, 1250)


def near_mask(material, node, edit, source=None, output=""):
    """Keeps a material's own gaps while transferring visible pixels to far terrain."""
    coverage = near_coverage(material, node)
    if source is None:
        return coverage
    result = node(unreal.MaterialExpressionMultiply, -350, 1250)
    edit.connect_material_expressions(source, output, result, "A")
    edit.connect_material_expressions(coverage, "", result, "B")
    return result


def create_base_material():
    """Solid blocks' faces: their tile, blended with listed neighbors near shared edges, and a faint tint."""
    path, material = new_material(MATERIAL_NAME)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    edit, node = material_nodes(material)
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    inputs = {**tile_inputs(node, "Tiles", default_texture), **blend_inputs(node, edit)}
    vertex_color = node(unreal.MaterialExpressionVertexColor, -1500, 960)
    inputs["Turns"] = node(unreal.MaterialExpressionComponentMask, -1200, 960, r=False, g=True, b=False, a=False)
    edit.connect_material_expressions(vertex_color, "", inputs["Turns"], "")
    inputs["GlowStrength"] = glow_strength(node)
    inputs["Surfaces"] = surface_texture(node, "Surfaces")
    inputs["FluidAppearance"] = surface_texture(node, "FluidAppearance")
    inputs["Time"] = node(unreal.MaterialExpressionTime, -1200, 1120)
    color = custom_node(material, BASE_HLSL, "VoxelBase", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -600, 0)
    outputs = []
    for output_name in ["Glow", "Surface", "NormalTS"]:
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", output_name)
        output.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        outputs.append(output)
    color.set_editor_property("additional_outputs", outputs)
    edit.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(color, "Glow", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.connect_material_property(color, "NormalTS", unreal.MaterialProperty.MP_NORMAL)
    edit.connect_material_property(near_mask(material, node, edit), "", unreal.MaterialProperty.MP_OPACITY_MASK)
    finish_material(material, path, surface_masks(node, edit, color, "Surface"))


def glow_strength(node):
    """How bright glowing voxels shine, as a multiple of their color (a material parameter, for tuning)."""
    return node(unreal.MaterialExpressionScalarParameter, -1500, 1040, parameter_name="GlowStrength", default_value=GLOW_STRENGTH)


def surface_texture(node, name):
    """An atlas of how voxels take light (roughness, specular, metallic in RGB), which the game binds by `name`."""
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    return node(unreal.MaterialExpressionTextureObjectParameter, -1500, -600, parameter_name=name, texture=default_texture)


def surface_masks(node, edit, source, output, channels=3):
    """The first `channels` of `source`'s `output` one by one: roughness, specular, then metallic."""
    masks = []
    for index in range(channels):
        mask = node(unreal.MaterialExpressionComponentMask, -300, 500 + index * 80, r=index == 0, g=index == 1, b=index == 2, a=False)
        edit.connect_material_expressions(source, output, mask, "")
        masks.append(mask)
    return masks


def connect_surface(edit, masks, attributes):
    """Connects roughness, specular and metallic masks (`surface_masks`) to a Make Material Attributes node."""
    for mask, pin in zip(masks, ["Roughness", "Specular", "Metallic"]):
        if not edit.connect_material_expressions(mask, "", attributes, pin):
            raise RuntimeError(f"Cannot connect the surface's {pin}")


def create_details_material():
    """Raised details in the volumes over faces (shells and skirts): masked, with a pixel depth offset, per-voxel normals and glow."""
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
    # How deep in the volume a vertex lies (crates/mesher/src/flat.rs): 0 on the shell, 1 at the bottom of a skirt.
    entry_color = node(unreal.MaterialExpressionVertexColor, -1500, 1180)
    inputs["Entry"] = node(unreal.MaterialExpressionComponentMask, -1200, 1180, r=False, g=False, b=True, a=False)
    edit.connect_material_expressions(entry_color, "", inputs["Entry"], "")
    inputs["DetailsDebug"] = node(unreal.MaterialExpressionScalarParameter, -1200, 1260, parameter_name="DetailsDebug", default_value=0.0)
    inputs["DetailsSurfaces"] = surface_texture(node, "DetailsSurfaces")
    camera_vector = node(unreal.MaterialExpressionCameraVectorWS, -1500, 1100)
    inputs["ViewTS"] = node(unreal.MaterialExpressionTransform, -1200, 1100,
                            transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                            transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    edit.connect_material_expressions(camera_vector, "", inputs["ViewTS"], "")
    details = custom_node(material, DETAILS_HLSL, "VoxelDetails", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -600, 0)
    outputs = []
    for output_name, output_type in [("Mask", unreal.CustomMaterialOutputType.CMOT_FLOAT1), ("Offset", unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                                     ("NormalTS", unreal.CustomMaterialOutputType.CMOT_FLOAT3), ("Glow", unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                                     ("Surface", unreal.CustomMaterialOutputType.CMOT_FLOAT3)]:
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", output_name)
        output.set_editor_property("output_type", output_type)
        outputs.append(output)
    details.set_editor_property("additional_outputs", outputs)
    attributes = node(unreal.MaterialExpressionMakeMaterialAttributes, -250, 0)
    for output, pin in [("", "BaseColor"), ("NormalTS", "Normal"), ("Offset", "PixelDepthOffset"), ("Glow", "EmissiveColor")]:
        if not edit.connect_material_expressions(details, output, attributes, pin):
            raise RuntimeError(f"Cannot connect the details material's {output or 'color'} to {pin}")
    edit.connect_material_expressions(near_mask(material, node, edit, details, "Mask"), "", attributes, "OpacityMask")
    connect_surface(edit, surface_masks(node, edit, details, "Surface"), attributes)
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
        "Surfaces": surface_texture(node, "Surfaces"),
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
    for key, channel, y in [("ConnectionDepth", "G", 940), ("Contacts", "B", 1020)]:
        inputs[key] = node(unreal.MaterialExpressionComponentMask, -1200, y, r=True, g=False, b=False, a=False)
        edit.connect_material_expressions(vertex_color, channel, inputs[key], "")

    surface = custom_node(material, SURFACE_HLSL, "VoxelSurface", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -700, 0)
    outputs = []
    for output_name, output_type in [("Mask", unreal.CustomMaterialOutputType.CMOT_FLOAT1), ("Depth", unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                                     ("HitNormal", unreal.CustomMaterialOutputType.CMOT_FLOAT3), ("Surface", unreal.CustomMaterialOutputType.CMOT_FLOAT3)]:
        output = unreal.CustomOutput()
        output.set_editor_property("output_name", output_name)
        output.set_editor_property("output_type", output_type)
        outputs.append(output)
    surface.set_editor_property("additional_outputs", outputs)
    # One Make Material Attributes node carries every output: Python has no pixel depth offset property.
    attributes = node(unreal.MaterialExpressionMakeMaterialAttributes, -300, 0)
    for output, pin in [("", "BaseColor"), ("HitNormal", "Normal"), ("Depth", "PixelDepthOffset")]:
        edit.connect_material_expressions(surface, output, attributes, pin)
    edit.connect_material_expressions(near_mask(material, node, edit, surface, "Mask"), "", attributes, "OpacityMask")
    connect_surface(edit, surface_masks(node, edit, surface, "Surface"), attributes)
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


def finish_material(material, path, surface=None):
    """Connects how the material takes light (`surface_masks`: roughness, specular, maybe metallic; else a roughness of
    0.85), then compiles and saves it."""
    edit = unreal.MaterialEditingLibrary
    if surface is None:
        roughness = edit.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 500)
        roughness.set_editor_property("r", 0.85)
        surface = [roughness]
    for mask, prop in zip(surface, [unreal.MaterialProperty.MP_ROUGHNESS, unreal.MaterialProperty.MP_SPECULAR, unreal.MaterialProperty.MP_METALLIC]):
        edit.connect_material_property(mask, "", prop)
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


# Near water, Unlit and translucent: the scene behind it (the translucent pass's copy of scene color) refracted by the
# waves and tinted by the water's depth toward its deep color, the screen reflected (the sky atmosphere where nothing on screen is),
# the two mixed by Fresnel, then the light's glint. The water's body takes light like land (what MPC_Light says), so it
# darkens at dusk and at night, and the sky's share of it (SkyShare) fades out under rock, so water in a cave gets no
# daylight, foam or sky reflection. Foam shows where the water is thin, at the shore, and the water fades out there to
# the ground. Opacity leaves room for the coverage fade between near and far water.
NEAR_WATER_HLSL = WATER_LIBRARY + WATER_SCREEN_LIBRARY + """
VoxelWater water;
VoxelWaterScreen screen;
float3 skyAmbient = SkyAmbient.xyz * SkyShare;
float3 lightColor = LightColor.xyz * SkyShare;
float3 up = float3(0.0, 0.0, 1.0);
float3 normal = normalize(Normal);
float3 N = normalize(normal + (water.Waves(WorldPos, Time, Camera) - up) * saturate(normal.z));
float aeration = water.Aeration(WorldPos, normal, Time);
float3 acrossFall = normalize(float3(-normal.y, normal.x, 0.0) + float3(0.0001, 0.0, 0.0));
N = normalize(N + acrossFall * (aeration - 0.25) * (1.0 - abs(normal.z)) * 0.2);
float3 position = SvPositionToTranslatedWorld(Parameters.SvPosition);
float3 toPixel = position - View.TranslatedWorldCameraOrigin;
float range = length(toPixel);
float3 V = -toPixel / range;
float waterW = Parameters.ScreenPosition.w;
float2 uv = SvPositionToBufferUV(Parameters.SvPosition);
float noise = frac(52.9829189 * frac(dot(Parameters.SvPosition.xy, float2(0.06711056, 0.00583715))));

// Refraction: the waves bend what lies behind, a little more the deeper it is, never to something in front of the water.
float3 viewN = mul(float4(N, 0.0), View.TranslatedWorldToView).xyz;
float3 viewUp = mul(float4(up, 0.0), View.TranslatedWorldToView).xyz;
float2 bend = (viewN.xy - viewUp.xy) * float2(1.0, -1.0) * 0.05 / (1.0 + waterW / 2000.0);
float2 behindUV = uv + bend;
float behindW = screen.Depth(behindUV);
if (behindW < waterW)
{
    behindUV = uv;
    behindW = screen.Depth(uv);
}
// Centimeters of water the view ray runs through.
float thickness = max(behindW - waterW, 0.0) * range / waterW;
float3 body = water.Body(skyAmbient, lightColor, TowardLight.xyz);
float3 transmit = exp(-float3(0.009, 0.0028, 0.0018) * thickness);
float3 refracted = screen.Color(behindUV) * transmit + water.Deep(body) * (1.0 - transmit);
float foam = max(saturate(1.0 - thickness / 35.0), aeration * 0.85);
refracted = lerp(refracted, body * float3(0.9, 0.95, 1.0), foam * 0.85);

// Reflection: the screen where the ray finds it, else the sky atmosphere's; rays pointing back at the camera see nothing
// of the screen. Reflections ripple less than the glint sparkles: the waves are flattened for them.
float3 Nr = normalize(lerp(normal, N, 0.4));
float3 R = reflect(-V, Nr);
R.z = abs(R.z);
float fresnel = water.Fresnel(saturate(dot(Nr, V))) * (1.0 - foam * 0.85);
float4 seen = float4(0.0, 0.0, 0.0, 0.0);
if (fresnel > 0.03 && dot(R, -V) > 0.05)
{
    seen = screen.March(position, R, noise);
}
float3 reflected = lerp(MaterialExpressionSkyAtmosphereViewLuminance(Parameters, R) * SkyShare, seen.rgb, seen.a);
Opacity = max(saturate(thickness / 10.0), aeration * 0.8);
return lerp(refracted, reflected, fresnel) + water.Glint(N, V, TowardLight.xyz, lightColor, 0.1);
"""


def create_water_material():
    path, material = new_material(WATER_NAME)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    edit, node = material_nodes(material)
    inputs = {
        "WorldPos": node(unreal.MaterialExpressionWorldPosition, -1100, -300),
        "Camera": node(unreal.MaterialExpressionCameraPositionWS, -1100, -220),
        "Time": node(unreal.MaterialExpressionTime, -1100, -140),
        "Normal": node(unreal.MaterialExpressionVertexNormalWS, -1100, -60),
        # Only in the graph so the renderer copies scene color for this material, and the sky atmosphere's luminance is
        # available to it (its HLSL reads the copy and calls the sky's function itself).
        "SceneColorRef": node(unreal.MaterialExpressionSceneColor, -1100, 20),
        "SkyRef": node(unreal.MaterialExpressionSkyAtmosphereViewLuminance, -1100, 60),
        **light_collection.inputs(node, -1100, 100),
    }
    water = custom_node(material, NEAR_WATER_HLSL, "VoxelWater", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -700, 0)
    custom_outputs(water, {"Opacity": unreal.CustomMaterialOutputType.CMOT_FLOAT1})
    edit.connect_material_property(water, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    opacity = node(unreal.MaterialExpressionMultiply, -300, 100)
    edit.connect_material_expressions(water, "Opacity", opacity, "A")
    edit.connect_material_expressions(near_coverage(material, node, clip_pixel=True), "", opacity, "B")
    edit.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


def create_entity_material():
    """Vertex colors arrive as sRGB bytes, and the material works in linear color. Vertex alpha below 255 glows
    (a wearable's glow colors): emissive is the color times (1 - alpha) times GLOW_STRENGTH, like blocks. The scalar
    parameter Hurt (0 to 1) tints it red, the flash of a creature that was just hit (UVoxelBodyComponent::FlashHurt)."""
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    path = f"{ENTITY_MATERIAL_FOLDER}/{ENTITY_MATERIAL_NAME}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = tools.create_asset(ENTITY_MATERIAL_NAME, ENTITY_MATERIAL_FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    # Creature bodies draw through their own vertex factory (Source/VoxelCreatureRendering), which compiles only for
    # materials marked Used with Geometry Cache: nothing else in the project uses that flag.
    material.set_editor_property("used_with_geometry_cache", True)
    edit = unreal.MaterialEditingLibrary
    vertex_color = edit.create_material_expression(material, unreal.MaterialExpressionVertexColor, -600, 0)
    to_linear = edit.create_material_expression(material, unreal.MaterialExpressionPower, -300, 0)
    to_linear.set_editor_property("const_exponent", 2.2)
    edit.connect_material_expressions(vertex_color, "", to_linear, "Base")
    hurt = edit.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -600, -200)
    hurt.set_editor_property("parameter_name", "Hurt")
    hurt.set_editor_property("default_value", 0.0)
    hurt_share = edit.create_material_expression(material, unreal.MaterialExpressionMultiply, -300, -200)
    hurt_share.set_editor_property("const_b", 0.6)
    edit.connect_material_expressions(hurt, "", hurt_share, "A")
    red = edit.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -300, -350)
    red.set_editor_property("constant", unreal.LinearColor(0.85, 0.06, 0.04, 1.0))
    tinted = edit.create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, -100, -100)
    edit.connect_material_expressions(to_linear, "", tinted, "A")
    edit.connect_material_expressions(red, "", tinted, "B")
    edit.connect_material_expressions(hurt_share, "", tinted, "Alpha")
    edit.connect_material_property(tinted, "", unreal.MaterialProperty.MP_BASE_COLOR)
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
    for mask, prop in zip(model_surface(material), [unreal.MaterialProperty.MP_ROUGHNESS, unreal.MaterialProperty.MP_SPECULAR]):
        edit.connect_material_property(mask, "", prop)

    local_position = edit.create_material_expression(material, unreal.MaterialExpressionPreSkinnedPosition, -1500, 400)
    bend = custom_node(material, PLANT_BEND_HLSL, "Bend", unreal.CustomMaterialOutputType.CMOT_FLOAT1, {"LocalPos": local_position}, -1200, 400)
    wind = add_wind(material, bend, 1.0)
    edit.connect_material_property(wind, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


# How bright a flame is now, from 1 - Flicker to 1: a few sines at a phase from its block's column, so
# neighbors never flicker in step. Only the flame flickers; the light the block gives stays steady.
# BlockPos is the model's origin (its block's bottom middle); its column sets the phase.
FLICKER_HLSL = """
uint2 column = (uint2)(int2)floor(BlockPos.xy / 100.0);
float phase = (float)(((column.x * 73856093u) ^ (column.y * 19349663u)) & 1023u) / 1024.0 * 6.2831853;
float wave = 0.5 + 0.25 * sin(Time * 9.1 + phase) + 0.15 * sin(Time * 15.7 + phase * 2.3) + 0.1 * sin(Time * 27.3 + phase * 4.1);
return 1.0 - Flicker * wave;
"""


def create_glow_model_material():
    """Models of blocks giving light (a torch): vertex colors like plants, without wind, and voxels
    with vertex alpha 255 shine (emissive), flickering as much as the block's light `flicker` says (Flicker)."""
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
    finish_material(material, path, model_surface(material))


def model_surface(material):
    """How a plant model's voxels take light: roughness and specular, which the game puts in each vertex's first uv
    (crates/mesher, the blocks' `surface`)."""
    edit, node = material_nodes(material)
    return surface_masks(node, edit, node(unreal.MaterialExpressionTextureCoordinate, -600, 500, coordinate_index=0), "", channels=2)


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
        soft = node(unreal.MaterialExpressionDepthFade, -450, -150, fade_distance_default=100.0)
        edit.connect_material_expressions(look, "Opacity", soft, "Opacity")
        edit.connect_material_property(soft, "", unreal.MaterialProperty.MP_OPACITY)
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

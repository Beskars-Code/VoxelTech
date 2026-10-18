"""Create the distant terrain materials with the editor closed, then quit.

UnrealEditor-Cmd.exe VoxelTech.uproject -run=pythonscript
    -script=Tools/assets/setup_horizon_assets.py -unattended -nosplash -nullrhi
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tile_atlas import GLOW_STRENGTH, TILE_ATLAS_HLSL, tile_inputs  # noqa: E402


# Far terrain is cut where detailed chunks are drawn, except at the seam (DetailSeam, set by the game): there it fades in
# over them with Unreal's temporal dither, and covers them fully a little past the detailed radius.
COVERAGE = """
float2 uv = (WorldPos.xy - Bounds.xy) / max(Bounds.z, 1.0);
float inside = all(uv >= 0.0) && all(uv < 1.0);
float covered = Texture2DSampleLevel(Mask, MaskSampler, uv, 0).r * inside;
float distanceToCamera = length(WorldPos.xy - Camera.xy);
float fade = saturate((distanceToCamera - Seam.x) / max(Seam.y - Seam.x, 1.0));
float overChunks = fade * step(distanceToCamera, Seam.z);
return max(1.0 - covered, overChunks) * step(distanceToCamera, Distance);
"""

# Move all far terrain by the same fraction along each camera ray. This preserves flat faces and tile joins even
# where adjacent faces have different vertex spacing. Coverage still limits the overlap with detailed terrain.
PULL = """
return (Camera - WorldPos) * Seam.w;
"""

WAVES = """
float2 p = WorldPos.xy * 0.01;
float2 slope = float2(cos(p.x * 0.35 + Time * 0.7), sin(p.y * 0.28 - Time * 0.5)) * 0.035;
return normalize(float3(slope, 1.0));
"""

# The near land's lights: the sun and the moon's light through the air, and the sky light's captured sky (Sky), so a
# sunset's color, clouds, storms and night come from the lights the sky actor sets.
LIGHTING = """
float3 n = normalize(Normal);
float sun = saturate(dot(n, normalize(SunDirection)));
float moon = saturate(dot(n, normalize(MoonDirection)));
return Color.rgb * (Sky * saturate(MeshUV.y) + (SunIlluminance * sun + MoonIlluminance * moon) / 3.14159265);
"""

# Far water mirrors the sky light toward grazing angles (Schlick), as near water does with specular 0.9 (7.2% head on).
MIRROR = """
float3 toCamera = normalize(Camera - WorldPos);
float3 n = normalize(Normal);
Reflected = reflect(-toCamera, n);
return 0.072 + 0.928 * pow(saturate(1.0 - abs(dot(n, toCamera))), 5.0);
"""

ATLAS_SAMPLE = """
struct VoxelHorizonAtlas
{
""" + TILE_ATLAS_HLSL + """
};
VoxelHorizonAtlas atlas;
Alpha = 1.0;
if (TileMarker.x < 0.5) { return Fallback.rgb; }
float tile = round(TileMarker.x) - 1.0;
float4 texel = atlas.SampleTile(Tiles, TilesSampler, tile, frac(RepeatUV), ddx(RepeatUV), ddy(RepeatUV),
                               TilesPerRow, TileRows, TileFill);
Alpha = texel.a;
return texel.rgb;
"""

GLOW = {
    "opaque": "return Color.rgb * (1.0 - AtlasAlpha) * GlowStrength;",
    "cutout": "return Color.rgb * VertexAlpha * GlowStrength;",
}


def keep_defined(parameters, defaults, kind):
    """The parameters `defaults` defines: existing ones keep their ids, missing ones are added, any others are dropped."""
    kept = [p for p in parameters if str(p.get_editor_property("parameter_name")) in defaults]
    known = {str(p.get_editor_property("parameter_name")) for p in kept}
    for name, value in defaults.items():
        if name in known:
            continue
        parameter = kind()
        parameter.set_editor_property("parameter_name", name)
        parameter.set_editor_property("default_value", value)
        kept.append(parameter)
    return kept


def create_collection():
    path = "/Game/Horizon/MPC_Horizon"
    collection = unreal.load_asset(path) or unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MPC_Horizon", "/Game/Horizon", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = keep_defined(collection.get_editor_property("scalar_parameters"), {"HorizonDistance": 30000000.0},
                           unreal.CollectionScalarParameter)
    # DetailSeam: where the fade starts and ends, where far terrain stops covering chunks, and its pull; zeros draw no seam.
    vectors = keep_defined(collection.get_editor_property("vector_parameters"),
                           {"CoverageBounds": unreal.LinearColor(0, 0, 192000, 0), "DetailSeam": unreal.LinearColor(0, 0, 0, 0)},
                           unreal.CollectionVectorParameter)
    collection.set_editor_property("scalar_parameters", scalars)
    collection.set_editor_property("vector_parameters", vectors)
    unreal.EditorAssetLibrary.save_loaded_asset(collection)
    return collection


def pin(name):
    value = unreal.CustomInput()
    value.set_editor_property("input_name", name)
    return value


def opacity_mask(material, node, connect, coverage):
    """The common detailed-chunk seam and fractional cutout coverage use the same temporal dither."""
    dither = node(unreal.MaterialExpressionMaterialFunctionCall, 0, 0)
    function = unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA")
    if not dither.set_material_function(function):
        raise RuntimeError("Cannot assign DitherTemporalAA")
    connect(coverage, dither, "Alpha Threshold")
    if not unreal.MaterialEditingLibrary.connect_material_property(dither, "Result", unreal.MaterialProperty.MP_OPACITY_MASK):
        raise RuntimeError("Cannot connect DitherTemporalAA to the opacity mask")


def create(name, kind, collection):
    water = kind == "liquid"
    folder = "/Game/Horizon"
    path = f"{folder}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", water)
    material.set_editor_property("tangent_space_normal", False)
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    def connect(source, destination, input_name, output=""):
        if not edit.connect_material_expressions(source, output, destination, input_name):
            raise RuntimeError(f"Cannot connect {input_name} on {destination.get_name()}")

    def custom(code, inputs, x, y, output=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
        result = node(unreal.MaterialExpressionCustom, x, y, code=code, output_type=output, inputs=[pin(key) for key in inputs])
        for key, source in inputs.items():
            expression, output_name = source if isinstance(source, tuple) else (source, "")
            connect(expression, result, key, output_name)
        return result

    def sky_light(direction, roughness, x, y, output=""):
        """The sky light's captured sky in a direction, blurred as a surface of that roughness sees it."""
        sample = node(unreal.MaterialExpressionSkyLightEnvMapSample, x, y)
        connect(direction, sample, "Direction", output)
        connect(node(unreal.MaterialExpressionConstant, x - 200, y + 100, r=roughness), sample, "Roughness")
        return sample

    color = node(unreal.MaterialExpressionVertexColor, -400, -300)
    # Positions before the material's offsets, so the seam's pull moves neither the coverage nor the waves.
    world = node(unreal.MaterialExpressionWorldPosition, -1000, 0,
                 world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    normal = node(unreal.MaterialExpressionPixelNormalWS, -1000, -400)
    sun_direction = node(unreal.MaterialExpressionSkyAtmosphereLightDirection, -1000, -500, light_index=0)
    sun_light = node(unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround, -1000, -600, light_index=0)
    moon_direction = node(unreal.MaterialExpressionSkyAtmosphereLightDirection, -1000, -800, light_index=1)
    moon_light = node(unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround, -1000, -900, light_index=1)
    camera = node(unreal.MaterialExpressionCameraPositionWS, -1000, 100)
    mask = node(unreal.MaterialExpressionTextureObjectParameter, -1000, 200,
                parameter_name="DetailedCoverage",
                texture=unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture"))
    bounds = node(unreal.MaterialExpressionCollectionParameter, -1000, 300, collection=collection, parameter_name="CoverageBounds")
    distance = node(unreal.MaterialExpressionCollectionParameter, -1000, 400, collection=collection, parameter_name="HorizonDistance")
    seam = node(unreal.MaterialExpressionCollectionParameter, -1000, 500, collection=collection, parameter_name="DetailSeam")
    uv = node(unreal.MaterialExpressionTextureCoordinate, -1000, 900)
    repeat_uv = node(unreal.MaterialExpressionTextureCoordinate, -1600, 900, coordinate_index=1)
    tile_marker = node(unreal.MaterialExpressionTextureCoordinate, -1600, 1000, coordinate_index=2)
    default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    atlas_inputs = {**tile_inputs(node, "Tiles", default_texture), "RepeatUV": repeat_uv,
                    "TileMarker": tile_marker, "Fallback": color}
    atlas = custom(ATLAS_SAMPLE, atlas_inputs, -800, -1100)
    alpha = unreal.CustomOutput()
    alpha.set_editor_property("output_name", "Alpha")
    alpha.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    atlas.set_editor_property("additional_outputs", [alpha])
    time = node(unreal.MaterialExpressionTime, -1000, 600)
    coverage_inputs = {"WorldPos": world, "Camera": camera, "Mask": mask, "Bounds": bounds, "Distance": distance, "Seam": seam}
    coverage = custom(COVERAGE, coverage_inputs, -400, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    if kind == "cutout":
        coverage = custom("return Coverage * Alpha;", {"Coverage": coverage, "Alpha": (atlas, "Alpha")},
                          -200, 100, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    opacity_mask(material, node, connect, coverage)
    offset = custom(PULL, {"WorldPos": world, "Camera": camera, "Seam": seam}, 0, 600)
    if water:
        normal = custom(WAVES, {"WorldPos": world, "Time": time}, -400, 600)
    edit.connect_material_property(offset, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    lighting_inputs = {"Color": atlas, "Normal": normal, "SunDirection": sun_direction, "SunIlluminance": sun_light,
                       "MoonDirection": moon_direction, "MoonIlluminance": moon_light, "Sky": sky_light(normal, 1.0, -400, -700), "MeshUV": uv}
    surface = custom(LIGHTING, lighting_inputs, 0, -300)
    if water:
        mirror = custom(MIRROR, {"Normal": normal, "WorldPos": world, "Camera": camera}, 0, -700, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        reflected = unreal.CustomOutput()
        reflected.set_editor_property("output_name", "Reflected")
        reflected.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        mirror.set_editor_property("additional_outputs", [reflected])
        mirrored = node(unreal.MaterialExpressionLinearInterpolate, 300, -400)
        connect(surface, mirrored, "A")
        connect(sky_light(mirror, 0.04, 0, -900, "Reflected"), mirrored, "B")
        connect(mirror, mirrored, "Alpha")
        surface = mirrored
    else:
        strength = node(unreal.MaterialExpressionScalarParameter, -800, 1200,
                        parameter_name="GlowStrength", default_value=GLOW_STRENGTH)
        glow = custom(GLOW[kind], {"Color": atlas, "AtlasAlpha": (atlas, "Alpha"),
                                  "VertexAlpha": (color, "A"), "GlowStrength": strength}, 0, 1100)
        emissive = node(unreal.MaterialExpressionAdd, 500, -300)
        connect(surface, emissive, "A")
        connect(glow, emissive, "B")
        surface = emissive
    edit.connect_material_property(surface, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


try:
    parameters = create_collection()
    create("M_VoxelHorizon", "opaque", parameters)
    create("M_VoxelHorizonCutout", "cutout", parameters)
    create("M_VoxelHorizonWater", "liquid", parameters)
finally:
    unreal.SystemLibrary.quit_editor()

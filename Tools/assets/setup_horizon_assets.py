"""Create the far terrain materials with the editor closed, then quit.

UnrealEditor-Cmd.exe VoxelTech.uproject -run=pythonscript
    -script=Tools/assets/setup_horizon_assets.py -unattended -nosplash -nullrhi

Far terrain (Source/VoxelTech/*/Horizon, after Voxy) is lit by the voxel lighting like near terrain, with the same block
textures, tint and surfaces (roughness, specular, metallic), so the two look alike where they meet. Both materials say they are used with the
Virtual Heightfield Mesh: the far terrain's vertex factory (VoxelHorizonQuadVertexFactory) compiles only for
materials that do, and nothing else in the project sets it. Far water draws its own color, unlit, from MPC_Light
(setup_lighting_assets.py, run it first): Fresnel between its deep color and the sky atmosphere's, and the light's glint.
"""

import os
import sys
from pathlib import Path

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import light_collection  # noqa: E402
from tile_atlas import GLOW_STRENGTH, TILE_ATLAS_HLSL, tile_inputs  # noqa: E402

SHADER_FOLDER = Path(__file__).parent / "shaders"
SURFACE_LIBRARY = (SHADER_FOLDER / "surface.hlsl").read_text(encoding="utf-8").replace("/* VOXEL_TILE_ATLAS */", TILE_ATLAS_HLSL)
COVERAGE_LIBRARY = (SHADER_FOLDER / "coverage.hlsl").read_text(encoding="utf-8")
WATER_LIBRARY = (SHADER_FOLDER / "water.hlsl").read_text(encoding="utf-8")

FOLDER = "/Game/Horizon"

# Near/far ownership uses world thresholds; parent/child LOD intervals share each screen pixel's threshold.
# Only the last 15% of the reach fades with temporal dither. Coverage stores near contribution, not a boolean.
COVERAGE = COVERAGE_LIBRARY + """
VoxelCoverage coverage;
float distanceToCamera = length(WorldPos.xy - Camera.xy);
float edge = saturate((Distance - distanceToCamera) / max(Distance * 0.15, 1.0));
return coverage.Far(Mask, MaskSampler, WorldPos, Bounds, Enabled, Interval, Parameters.SvPosition.xy) * edge;
"""

# Near terrain's look (setup_editor_assets.py, BASE_HLSL): the block's tile repeated once per block, a faint tint per
# block face, and glow where the tile's alpha says. Far cells also darken with the sky light in front of them (UV2.x),
# like Minecraft's light levels, so cave mouths and the ground under overhangs read dark. UV2.y is the detail level + 1
# while voxel.Horizon.Debug 32 asks to color far terrain by level.
SURFACE = SURFACE_LIBRARY + """
VoxelBlend blend;
float2 localUV = frac(RepeatUV);
float2 plane = float2(dot(WorldPos, Tangent), dot(WorldPos, Bitangent)) / 100.0 - localUV;
float layer = round(dot(WorldPos, cross(Tangent, Bitangent)) / 100.0);
float3 color = blend.SampleBase(Tiles, TilesSampler, Surfaces, SurfacesSampler, FluidAppearance, FluidAppearanceSampler, localUV, ddx(RepeatUV), ddy(RepeatUV),
                               TileAndGlow.x, float4(BesideU, BesideV), (int)round(Blends * 255.0), Turns,
                               plane, layer, TilesPerRow, TileRows, TileFill, GlowStrength, Time, Glow, Surface, NormalTS);
float light = lerp(0.1, 1.0, pow(saturate(Sky.x), 1.5));
Glow *= TileAndGlow.y > 0.5 ? 1.0 : 0.0;
if (Sky.y > 0.5)
{
    // voxel.Horizon.Debug 32: every detail level in its own hue, level 0 red.
    float hue = frac((Sky.y - 1.0) * 0.13);
    return saturate(abs(frac(hue + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0) * light;
}
return color * light;
"""

# Far water, Unlit: near water's look (setup_editor_assets.py, NEAR_WATER_HLSL) without the scene behind it, which is too
# far to matter: its deep color, the sky atmosphere mirrored by Fresnel, and the light's glint, with near water's waves.
FAR_WATER_HLSL = WATER_LIBRARY + """
VoxelWater water;
float3 skyAmbient = SkyAmbient.xyz * SkyShare;
float3 lightColor = LightColor.xyz * SkyShare;
float3 N = water.Waves(WorldPos, Time, Camera);
float3 Nr = normalize(lerp(float3(0.0, 0.0, 1.0), N, 0.4));
float3 R = reflect(-V, Nr);
R.z = abs(R.z);
float3 body = water.Body(skyAmbient, lightColor, TowardLight.xyz);
float aeration = water.Aeration(WorldPos, normalize(Normal), Time);
float3 deep = lerp(water.Deep(body), body * float3(0.9, 0.95, 1.0), aeration * 0.85);
float3 sky = MaterialExpressionSkyAtmosphereViewLuminance(Parameters, R) * SkyShare;
return lerp(deep, sky, water.Fresnel(saturate(dot(Nr, V)))) + water.Glint(N, V, TowardLight.xyz, lightColor, 0.1);
"""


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
    path = f"{FOLDER}/MPC_Horizon"
    collection = unreal.load_asset(path) or unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MPC_Horizon", FOLDER, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = keep_defined(collection.get_editor_property("scalar_parameters"), {"HorizonDistance": 30000000.0, "HorizonEnabled": 0.0},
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


def output(name, kind):
    value = unreal.CustomOutput()
    value.set_editor_property("output_name", name)
    value.set_editor_property("output_type", kind)
    return value


def create(name, water, collection):
    path = f"{FOLDER}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    material.set_editor_property("opacity_mask_clip_value", 0.5)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT if water else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    material.set_editor_property("used_with_virtual_heightfield_mesh", True)
    edit = unreal.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expression = edit.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    def connect(source, destination, input_name, output_name=""):
        if not edit.connect_material_expressions(source, output_name, destination, input_name):
            raise RuntimeError(f"Cannot connect {input_name} on {destination.get_name()}")

    def custom(code, inputs, x, y, kind=unreal.CustomMaterialOutputType.CMOT_FLOAT3, outputs=()):
        result = node(unreal.MaterialExpressionCustom, x, y, code=code, output_type=kind,
                      inputs=[pin(key) for key in inputs], additional_outputs=list(outputs))
        for key, source in inputs.items():
            expression, output_name = source if isinstance(source, tuple) else (source, "")
            connect(expression, result, key, output_name)
        return result

    # Far terrain has no material offsets: the vertex factory bends it with the planet and pulls it toward the camera.
    world = node(unreal.MaterialExpressionWorldPosition, -1400, 0)
    unbent_xy = node(unreal.MaterialExpressionTextureCoordinate, -1700, -100, coordinate_index=6)
    unbent_z_pair = node(unreal.MaterialExpressionTextureCoordinate, -1700, -20, coordinate_index=7)
    unbent_z = node(unreal.MaterialExpressionComponentMask, -1500, -20, r=True, g=False, b=False, a=False)
    connect(unbent_z_pair, unbent_z, "")
    unbent = node(unreal.MaterialExpressionAppendVector, -1200, -100)
    connect(unbent_xy, unbent, "A")
    connect(unbent_z, unbent, "B")
    camera = node(unreal.MaterialExpressionCameraPositionWS, -1400, 100)
    mask = node(unreal.MaterialExpressionTextureObjectParameter, -1400, 200, parameter_name="DetailedCoverage",
                texture=unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture"))
    bounds = node(unreal.MaterialExpressionCollectionParameter, -1400, 300, collection=collection, parameter_name="CoverageBounds")
    distance = node(unreal.MaterialExpressionCollectionParameter, -1400, 400, collection=collection, parameter_name="HorizonDistance")
    enabled = node(unreal.MaterialExpressionCollectionParameter, -1400, 500, collection=collection, parameter_name="HorizonEnabled")
    interval = node(unreal.MaterialExpressionTextureCoordinate, -1400, 580, coordinate_index=5)
    coverage = custom(COVERAGE, {"WorldPos": unbent, "Camera": camera, "Mask": mask, "Bounds": bounds, "Distance": distance,
                                 "Enabled": enabled, "Interval": interval}, -800, 200, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    dither = node(unreal.MaterialExpressionMaterialFunctionCall, -400, 200)
    if not dither.set_material_function(unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA")):
        raise RuntimeError("Cannot assign DitherTemporalAA")
    connect(coverage, dither, "Alpha Threshold")
    edit.connect_material_property(dither, "Result", unreal.MaterialProperty.MP_OPACITY_MASK)

    if water:
        # Far water is opaque, its color all its own.
        time = node(unreal.MaterialExpressionTime, -1400, 700)
        view = node(unreal.MaterialExpressionCameraVectorWS, -1400, 780)
        light = light_collection.inputs(node, -1700, 900)
        # Only in the graph so the sky atmosphere's luminance is available to the HLSL, which calls the sky's function itself.
        sky = node(unreal.MaterialExpressionSkyAtmosphereViewLuminance, -1400, 860)
        color = custom(FAR_WATER_HLSL, {"WorldPos": world, "Camera": camera, "Time": time, "V": view, "SkyRef": sky,
                                     "Normal": node(unreal.MaterialExpressionVertexNormalWS, -1400, 820), **light}, -400, -200)
        edit.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        default_texture = unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture")
        inputs = tile_inputs(node, "Tiles", default_texture)
        inputs["RepeatUV"] = node(unreal.MaterialExpressionTextureCoordinate, -1400, -500, coordinate_index=0)
        inputs["TileAndGlow"] = node(unreal.MaterialExpressionTextureCoordinate, -1400, -400, coordinate_index=1)
        inputs["Sky"] = node(unreal.MaterialExpressionTextureCoordinate, -1400, -300, coordinate_index=2)
        inputs["BesideU"] = node(unreal.MaterialExpressionTextureCoordinate, -1400, -220, coordinate_index=3)
        inputs["BesideV"] = node(unreal.MaterialExpressionTextureCoordinate, -1400, -140, coordinate_index=4)
        vertex_color = node(unreal.MaterialExpressionVertexColor, -1700, -400)
        inputs["Blends"] = node(unreal.MaterialExpressionComponentMask, -1500, -380, r=True, g=False, b=False, a=False)
        inputs["Turns"] = node(unreal.MaterialExpressionComponentMask, -1500, -300, r=False, g=True, b=False, a=False)
        connect(vertex_color, inputs["Blends"], "")
        connect(vertex_color, inputs["Turns"], "")
        inputs["WorldPos"] = unbent
        for key, axis, y in [("Tangent", unreal.LinearColor(1, 0, 0, 0), -800), ("Bitangent", unreal.LinearColor(0, 1, 0, 0), -700)]:
            vector = node(unreal.MaterialExpressionConstant3Vector, -1700, y, constant=axis)
            inputs[key] = node(unreal.MaterialExpressionTransform, -1400, y,
                               transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT,
                               transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
            connect(vector, inputs[key], "")
        inputs["GlowStrength"] = node(unreal.MaterialExpressionScalarParameter, -1400, -900,
                                      parameter_name="GlowStrength", default_value=GLOW_STRENGTH)
        # The game binds the same surface atlas as near terrain's (UVoxelTerrainSubsystem::BindTileAtlas).
        inputs["Surfaces"] = node(unreal.MaterialExpressionTextureObjectParameter, -1400, -1000, parameter_name="Surfaces",
                                  texture=default_texture)
        inputs["FluidAppearance"] = node(unreal.MaterialExpressionTextureObjectParameter, -1400, -1100, parameter_name="FluidAppearance",
                                         texture=default_texture)
        inputs["Time"] = node(unreal.MaterialExpressionTime, -1400, -1180)
        surface = custom(SURFACE, inputs, -400, -500, outputs=[output("Glow", unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                                                              output("Surface", unreal.CustomMaterialOutputType.CMOT_FLOAT3),
                                                              output("NormalTS", unreal.CustomMaterialOutputType.CMOT_FLOAT3)])
        edit.connect_material_property(surface, "", unreal.MaterialProperty.MP_BASE_COLOR)
        edit.connect_material_property(surface, "Glow", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        edit.connect_material_property(surface, "NormalTS", unreal.MaterialProperty.MP_NORMAL)
        for index, prop in enumerate([unreal.MaterialProperty.MP_ROUGHNESS, unreal.MaterialProperty.MP_SPECULAR, unreal.MaterialProperty.MP_METALLIC]):
            channel = node(unreal.MaterialExpressionComponentMask, -150, 700 + index * 80, r=index == 0, g=index == 1, b=index == 2, a=False)
            connect(surface, channel, "", "Surface")
            edit.connect_material_property(channel, "", prop)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


try:
    parameters = create_collection()
    create("M_VoxelHorizon", False, parameters)
    create("M_VoxelHorizonWater", True, parameters)
    # Far leaves are solid now, drawn by M_VoxelHorizon.
    retired = f"{FOLDER}/M_VoxelHorizonCutout"
    if unreal.EditorAssetLibrary.does_asset_exist(retired):
        unreal.EditorAssetLibrary.delete_asset(retired)
finally:
    unreal.SystemLibrary.quit_editor()

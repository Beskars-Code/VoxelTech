"""Create the distant terrain materials with the editor closed, then quit.

UnrealEditor-Cmd.exe VoxelTech.uproject -run=pythonscript
    -script=Tools/assets/setup_horizon_assets.py -unattended -nosplash -nullrhi
"""

import unreal


# Far terrain is cut where detailed chunks are drawn, except at the seam (DetailSeam, set by the game): there it fades in
# over them with a 4x4 ordered (Bayer) dither, as in Distant Horizons, and covers them fully a little past the detailed radius.
COVERAGE = """
float2 uv = (WorldPos.xy - Bounds.xy) / max(Bounds.z, 1.0);
float inside = all(uv >= 0.0) && all(uv < 1.0);
float covered = Texture2DSampleLevel(Mask, MaskSampler, uv, 0).r * inside;
float distanceToCamera = length(WorldPos.xy - Camera.xy);
uint2 cell = uint2(Parameters.SvPosition.xy) & 3u;
uint2 low = cell & 1u;
uint2 high = cell >> 1u;
float bayer = ((((low.x ^ low.y) << 3) | (low.y << 2) | ((high.x ^ high.y) << 1) | high.y) + 0.5) / 16.0;
float fade = saturate((distanceToCamera - Seam.x) / max(Seam.y - Seam.x, 1.0));
float overChunks = step(bayer, fade) * step(distanceToCamera, Seam.z);
return max(1.0 - covered, overChunks) * step(distanceToCamera, Distance);
"""

# At the seam far terrain moves a little toward the camera along each view ray, so it stays on the same pixels and
# wins over the detailed chunks it replaces.
PULL = """
float distanceToCamera = length(WorldPos.xy - Camera.xy);
float inSeam = step(Seam.x, distanceToCamera) * step(distanceToCamera, Seam.z);
return (Camera - WorldPos) * Seam.w * inSeam;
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
return Color.rgb * (Sky + (SunIlluminance * sun + MoonIlluminance * moon) / 3.14159265);
"""

# Far water mirrors the sky light toward grazing angles (Schlick), as near water does with specular 0.9 (7.2% head on).
MIRROR = """
float3 toCamera = normalize(Camera - WorldPos);
float3 n = normalize(Normal);
Reflected = reflect(-toCamera, n);
return 0.072 + 0.928 * pow(saturate(1.0 - abs(dot(n, toCamera))), 5.0);
"""

# A quantized per-block variation, as Distant Horizons breaks up its flat colors; it fades out past 1 km.
GRAIN = """
float3 block = floor(WorldPos / 100.0);
float hash = frac(sin(dot(block, float3(12.9898, 78.233, 37.719))) * 43758.5453);
float reach = saturate(1.0 - length(WorldPos.xy - Camera.xy) / 102400.0);
return Color.rgb * (1.0 + (floor(hash * 4.0) / 3.0 - 0.5) * 0.1 * reach);
"""

MORPH = """
float blend = smoothstep(0.0, 0.25, max(Time - Tile.a, 0.0));
return float3(0.0, 0.0, MeshUV.x * (1.0 - blend));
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


def create(name, water, collection):
    folder = "/Game/Horizon"
    path = f"{folder}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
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
            connect(source, result, key)
        return result

    def sky_light(direction, roughness, x, y, output=""):
        """The sky light's captured sky in a direction, blurred as a surface of that roughness sees it."""
        sample = node(unreal.MaterialExpressionSkyLightEnvMapSample, x, y)
        connect(direction, sample, "Direction", output)
        connect(node(unreal.MaterialExpressionConstant, x - 200, y + 100, r=roughness), sample, "Roughness")
        return sample

    color = node(unreal.MaterialExpressionVertexColor, -400, -300)
    # Positions before the material's own offsets, so the seam's pull moves neither the coverage, the grain nor the waves.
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
    tile = node(unreal.MaterialExpressionVectorParameter, -1000, 800, parameter_name="TileData",
                use_custom_primitive_data=True, primitive_data_index=0, default_value=unreal.LinearColor(0, 0, 1500, -100))
    # The RGBA output carries MorphStart in alpha; the default vector output is RGB only.
    tile_rgba = node(unreal.MaterialExpressionAppendVector, -700, 800)
    edit.connect_material_expressions(tile, "", tile_rgba, "A")
    edit.connect_material_expressions(tile, "A", tile_rgba, "B")
    uv = node(unreal.MaterialExpressionTextureCoordinate, -1000, 900)
    time = node(unreal.MaterialExpressionTime, -1000, 600)
    coverage_inputs = {"WorldPos": world, "Camera": camera, "Mask": mask, "Bounds": bounds, "Distance": distance, "Seam": seam}
    coverage = custom(COVERAGE, coverage_inputs, -400, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    edit.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    offset = custom(PULL, {"WorldPos": world, "Camera": camera, "Seam": seam}, 0, 600)
    if water:
        normal = custom(WAVES, {"WorldPos": world, "Time": time}, -400, 600)
    else:
        color = custom(GRAIN, {"Color": color, "WorldPos": world, "Camera": camera}, -400, -900)
        morph = custom(MORPH, {"MeshUV": uv, "Time": time, "Tile": tile_rgba}, 0, 800)
        pull = offset
        offset = node(unreal.MaterialExpressionAdd, 250, 700)
        connect(morph, offset, "A")
        connect(pull, offset, "B")
    edit.connect_material_property(offset, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    lighting_inputs = {"Color": color, "Normal": normal, "SunDirection": sun_direction, "SunIlluminance": sun_light,
                       "MoonDirection": moon_direction, "MoonIlluminance": moon_light, "Sky": sky_light(normal, 1.0, -400, -700)}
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
    edit.connect_material_property(surface, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


try:
    parameters = create_collection()
    create("M_VoxelHorizon", False, parameters)
    create("M_VoxelHorizonWater", True, parameters)
finally:
    unreal.SystemLibrary.quit_editor()

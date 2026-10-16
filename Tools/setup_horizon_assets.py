"""Create the distant terrain materials with the editor closed, then quit.

UnrealEditor-Cmd.exe VoxelTech.uproject -run=pythonscript
    -script=Tools/setup_horizon_assets.py -unattended -nosplash -nullrhi
"""

import unreal


COVERAGE = """
float2 uv = (WorldPos.xy - Bounds.xy) / max(Bounds.z, 1.0);
float inside = all(uv >= 0.0) && all(uv < 1.0);
float covered = Texture2DSampleLevel(Mask, MaskSampler, uv, 0).r * inside;
float distanceToCamera = length(WorldPos.xy - Camera.xy);
return (1.0 - covered) * step(distanceToCamera, Distance);
"""

WAVES = """
float2 p = WorldPos.xy * 0.01;
float2 slope = float2(cos(p.x * 0.35 + Time * 0.7), sin(p.y * 0.28 - Time * 0.5)) * 0.035;
return normalize(float3(slope, 1.0));
"""

LIGHTING = """
float diffuse = saturate(dot(normalize(Normal), normalize(SunDirection)));
float moonDiffuse = saturate(dot(normalize(Normal), normalize(MoonDirection)));
return Color.rgb * (Ambient.rgb + SunIlluminance * (diffuse / 3.14159265) + MoonIlluminance * (moonDiffuse / 3.14159265));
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


def create_collection():
    path = "/Game/Horizon/MPC_Horizon"
    collection = unreal.load_asset(path) or unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "MPC_Horizon", "/Game/Horizon", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    scalars = list(collection.get_editor_property("scalar_parameters"))
    vectors = list(collection.get_editor_property("vector_parameters"))
    known = {str(p.get_editor_property("parameter_name")) for p in scalars + vectors}
    if "HorizonDistance" not in known:
        parameter = unreal.CollectionScalarParameter()
        parameter.set_editor_property("parameter_name", "HorizonDistance")
        parameter.set_editor_property("default_value", 30000000.0)
        scalars.append(parameter)
    for name, value in [("CoverageBounds", (0, 0, 192000, 0)), ("AmbientLight", (0.25, 0.25, 0.25, 1))]:
        if name not in known:
            parameter = unreal.CollectionVectorParameter()
            parameter.set_editor_property("parameter_name", name)
            parameter.set_editor_property("default_value", unreal.LinearColor(*value))
            vectors.append(parameter)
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

    def connect(source, destination, input_name):
        if not edit.connect_material_expressions(source, "", destination, input_name):
            raise RuntimeError(f"Cannot connect {input_name} on {destination.get_name()}")

    def custom(code, inputs, x, y, output=unreal.CustomMaterialOutputType.CMOT_FLOAT3):
        result = node(unreal.MaterialExpressionCustom, x, y, code=code, output_type=output, inputs=[pin(key) for key in inputs])
        for key, source in inputs.items():
            connect(source, result, key)
        return result

    color = node(unreal.MaterialExpressionVertexColor, -400, -300)
    world = node(unreal.MaterialExpressionWorldPosition, -1000, 0)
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
    ambient = node(unreal.MaterialExpressionCollectionParameter, -1000, -700, collection=collection, parameter_name="AmbientLight")
    tile = node(unreal.MaterialExpressionVectorParameter, -1000, 800, parameter_name="TileData",
                use_custom_primitive_data=True, primitive_data_index=0, default_value=unreal.LinearColor(0, 0, 1500, -100))
    # The RGBA output carries MorphStart in alpha; the default vector output is RGB only.
    tile_rgba = node(unreal.MaterialExpressionAppendVector, -700, 800)
    edit.connect_material_expressions(tile, "", tile_rgba, "A")
    edit.connect_material_expressions(tile, "A", tile_rgba, "B")
    uv = node(unreal.MaterialExpressionTextureCoordinate, -1000, 900)
    time = node(unreal.MaterialExpressionTime, -1000, 600)
    inputs = {"WorldPos": world, "Camera": camera, "Mask": mask, "Bounds": bounds, "Distance": distance}
    coverage = node(unreal.MaterialExpressionCustom, -400, 0, code=COVERAGE,
                    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                    inputs=[pin(key) for key in inputs])
    for key, source in inputs.items():
        connect(source, coverage, key)
    edit.connect_material_property(coverage, "", unreal.MaterialProperty.MP_OPACITY_MASK)
    if water:
        waves = node(unreal.MaterialExpressionCustom, -400, 600, code=WAVES,
                     output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                     inputs=[pin("WorldPos"), pin("Time")])
        connect(world, waves, "WorldPos")
        connect(time, waves, "Time")
        normal = waves
    else:
        color = custom(GRAIN, {"Color": color, "WorldPos": world, "Camera": camera}, -400, -900)
        morph = custom(MORPH, {"MeshUV": uv, "Time": time, "Tile": tile_rgba}, 0, 800)
        edit.connect_material_property(morph, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    lighting_inputs = {"Color": color, "Normal": normal, "SunDirection": sun_direction, "SunIlluminance": sun_light,
                       "MoonDirection": moon_direction, "MoonIlluminance": moon_light, "Ambient": ambient}
    lighting = custom(LIGHTING, lighting_inputs, 0, -300)
    edit.connect_material_property(lighting, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {path}")


try:
    parameters = create_collection()
    create("M_VoxelHorizon", False, parameters)
    create("M_VoxelHorizonWater", True, parameters)
finally:
    unreal.SystemLibrary.quit_editor()

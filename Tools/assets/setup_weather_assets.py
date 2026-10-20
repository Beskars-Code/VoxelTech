"""Creates the weather assets with the editor closed, then quits.

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" "$PWD\\VoxelTech.uproject" -run=pythonscript -script="$PWD\\Tools\\assets\\setup_weather_assets.py" -unattended -nosplash -nullrhi

It makes, in /Game/Weather:
- MPC_Weather: values the game sets every frame for every material: the wind's
  direction, sway phase and gustiness, and the area the weather map covers.
- RT_WeatherMap: the weather map around the player, written by the game
  (UVoxelWeatherSubsystem): red is the wind's strength (km/h / 100), green how
  wet the ground is. Plants and leaves read it, so a windy plain sways harder
  than the forest next to it, and M_VoxelWetness darkens wet ground.
- M_VoxelPrecipitation: rain, snow or dust. Thousands of small quads whose
  positions the vertex shader moves through a box around the camera; quads below
  a roof (the shelter map the game writes from the loaded blocks) are hidden.
- M_VoxelLightning: lightning's lines and glows: a white-hot core in a soft
  glow of the bolt's color, shown as far as the leader has grown.
- M_VoxelWetness: a decal around the player that makes wet ground darker and
  shinier (the voxel lighting's highlight and screen-space reflections show it), from the weather map's green channel.

setup_editor_assets.py imports `add_wind` from here for the plant and leaves materials.
"""

import unreal

FOLDER = "/Game/Weather"
COLLECTION_PATH = f"{FOLDER}/MPC_Weather"
MAP_PATH = f"{FOLDER}/RT_WeatherMap"
MAP_SIDE = 64
# Wind strength the map shows before the game writes it: a light breeze.
MAP_CALM = 0.15

COLLECTION_SCALARS = [("WindPhase", 0.0), ("Gusts", 0.3)]
# MapArea: x and y are the map's corner, z its width, in centimeters.
COLLECTION_VECTORS = [("WindDirection", (1.0, 0.0, 0.0, 0.0)), ("MapArea", (0.0, 0.0, 1.0, 0.0))]

# Moves a vertex with the wind. `Bend` is how much the vertex may move (0 at a
# plant's foot, 1 at its top); `Scale` shrinks it for stiffer things (leaves).
# Strength comes from the weather map, so it differs from place to place:
# a slow sway and a lean along the wind, and a quick shiver in strong wind.
WIND_HLSL = """
float2 uv = (WorldPos.xy - MapArea.xy) / max(MapArea.z, 1.0);
float strength = Texture2DSampleLevel(Map, MapSampler, saturate(uv), 0).r;
float push = saturate(strength * 100.0 / 80.0);
float wave = Phase + dot(WorldPos.xy, float2(0.011, 0.007));
float gust = 1.0 + Gusts * 0.6 * sin(Phase * 0.31 + dot(WorldPos.xy, float2(0.0023, 0.0019)));
float lean = push * push * 14.0 * gust;
float sway = (2.0 + 10.0 * push) * sin(wave);
float flutter = 3.0 * push * push * sin(Time * 11.0 + dot(WorldPos.xy, float2(0.13, 0.17)));
float2 along = normalize(Direction.xy + float2(1e-4, 0.0));
float2 side = float2(-along.y, along.x);
float2 offset = along * (lean + sway) + side * (0.35 * sway * cos(wave * 0.7) + flutter);
return float3(offset, -0.25 * lean) * Scale * Bend;
"""

# Where one precipitation quad sits around the camera, from its random seeds:
# a point in a box that moves with the precipitation's velocity (Phase, which
# the game keeps as a fraction of the box so precision never runs out), plus a
# sideways flutter. Hidden quads (beyond the amount, or under a roof) move far below the world.
PRECIPITATION_HLSL = """
float3 cell = frac(float3(SeedA.x, SeedA.y, SeedB.x) + Phase.xyz);
float3 rel = (cell - 0.5) * Box.xyz;
float swirl = Time * (0.6 + frac(SeedA.x * 7.31 + SeedB.x * 3.17) * 0.8) + SeedA.y * 6.2831;
rel.xy += float2(sin(swirl), cos(swirl * 1.3)) * Flutter;
float visible = step(SeedB.y, Amount);
float2 uv = (rel.xy - ShelterArea.xy) / max(ShelterArea.z, 1.0);
float inside = (all(uv > 0.0) && all(uv < 1.0)) ? 1.0 : 0.0;
float roof = Texture2DSampleLevel(Shelter, ShelterSampler, saturate(uv), 0).r;
visible *= 1.0 - inside * step(CameraZ + rel.z, roof);
if (visible < 0.5) { return float3(0.0, 0.0, -1.0e7); }
float3 along = normalize(Velocity.xyz + float3(0.0, 0.0, -1.0));
float3 view = normalize(rel + float3(0.0, 0.0, 1e-3));
float3 across = normalize(cross(along, view) + float3(1e-5, 0.0, 0.0));
float2 corner = Corner - 0.5;
return rel + across * corner.x * Width + along * corner.y * Length;
"""

# A soft streak or flake: bright along its middle, fading at its ends, near the
# box's sides (where quads wrap around) and right at the camera. `Rel` is the
# pixel's position from the camera (the actor sits on the camera).
STREAK_HLSL = """
float2 c = Corner * 2.0 - 1.0;
float shape = saturate(1.0 - c.x * c.x) * sqrt(saturate(1.0 - c.y * c.y));
float2 edge = abs(Rel.xy) / max(Box.xy * 0.5, 1.0);
float fade = 1.0 - smoothstep(0.65, 1.0, max(edge.x, edge.y));
fade *= 1.0 - smoothstep(0.7, 1.0, abs(Rel.z) / max(Box.z * 0.5, 1.0));
fade *= smoothstep(40.0, 160.0, length(Rel));
return Opacity * shape * fade;
"""


# Lightning's lines and glows (AVoxelLightningBolt). `Offset` is where the pixel
# sits from the middle of its line or glow, in half widths. `Look` is the vertex's
# brightness, when the leader reaches it (0 at the cloud, 1 at the ground; `Reach`
# is how far it has grown) and whether it is a fork (later strokes dim forks to
# `ForkLight`); `Core` is 1 where a line has a white-hot core. A line is `Spread`
# times wider than its core: the rest is a soft glow, a deeper shade of the bolt's color.
LIGHTNING_HLSL = """
float d = length(Offset);
float core = Core * exp(-1.5 * (d * Spread) * (d * Spread));
float halo = 0.25 * pow(saturate(1.0 - d), 2.0);
float shown = step(Look.g, Reach) * Look.r * lerp(1.0, ForkLight, Look.b);
float3 tint = Color.rgb * Color.rgb * Color.rgb;
return Glow * shown * (core * lerp(Color.rgb, float3(1.0, 1.0, 1.0), 0.7) + halo * tint);
"""


# How strongly the wet-ground decal covers a pixel: the weather map's wetness there,
# so a wet forest beside a dry desert shows the difference.
WETNESS_HLSL = """
float2 uv = (WorldPos.xy - MapArea.xy) / max(MapArea.z, 1.0);
return Texture2DSampleLevel(Map, MapSampler, saturate(uv), 0).g * 0.45;
"""


def pin(name):
    value = unreal.CustomInput()
    value.set_editor_property("input_name", name)
    return value


def custom(material, code, description, output_type, inputs, x, y):
    edit = unreal.MaterialEditingLibrary
    node = edit.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("description", description)
    node.set_editor_property("output_type", output_type)
    node.set_editor_property("inputs", [pin(name) for name in inputs])
    # A source is an expression, or (expression, output name) for one of its other outputs.
    for name, source in inputs.items():
        source, output = source if isinstance(source, tuple) else (source, "")
        if not edit.connect_material_expressions(source, output, node, name):
            raise RuntimeError(f"{description}: could not connect '{output}' to {name}")
    return node


def expression(material, kind, x, y, **properties):
    node = unreal.MaterialEditingLibrary.create_material_expression(material, kind, x, y)
    for key, value in properties.items():
        node.set_editor_property(key, value)
    return node


def collection_value(material, name, x, y):
    collection = unreal.load_asset(COLLECTION_PATH)
    if collection is None:
        raise RuntimeError(f"{COLLECTION_PATH} is missing: run Tools/assets/setup_weather_assets.py first")
    node = expression(material, unreal.MaterialExpressionCollectionParameter, x, y)
    node.set_editor_property("collection", collection)
    node.set_editor_property("parameter_name", name)
    return node


def add_wind(material, bend, scale, x=-900, y=400):
    """A wind node for a material's world position offset. `bend` is an expression (0 to 1 per vertex)."""
    weather_map = unreal.load_asset(MAP_PATH)
    if weather_map is None:
        raise RuntimeError(f"{MAP_PATH} is missing: run Tools/assets/setup_weather_assets.py first")
    inputs = {
        "WorldPos": expression(material, unreal.MaterialExpressionWorldPosition, x - 300, y),
        "Bend": bend,
        "Scale": expression(material, unreal.MaterialExpressionConstant, x - 300, y + 80, r=scale),
        "Map": expression(material, unreal.MaterialExpressionTextureObject, x - 300, y + 160, texture=weather_map),
        "MapArea": collection_value(material, "MapArea", x - 300, y + 240),
        "Direction": collection_value(material, "WindDirection", x - 300, y + 320),
        "Phase": collection_value(material, "WindPhase", x - 300, y + 400),
        "Gusts": collection_value(material, "Gusts", x - 300, y + 480),
        "Time": expression(material, unreal.MaterialExpressionTime, x - 300, y + 560),
    }
    return custom(material, WIND_HLSL, "Wind", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, x, y)


def create(path, asset_class, factory):
    folder, name = path.rsplit("/", 1)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, asset_class, factory)


def replace(path, asset_class, factory):
    # Load it directly: a commandlet's asset registry may not list a folder made this session.
    existing = unreal.load_asset(path)
    if existing is not None:
        unreal.EditorAssetLibrary.delete_loaded_asset(existing)
    return create(path, asset_class, factory)


def keep_or_create(path, asset_class, factory):
    """The asset if it exists, so materials that point at its parameters stay valid; otherwise a new one."""
    return unreal.load_asset(path) or create(path, asset_class, factory)


def create_collection():
    collection = keep_or_create(COLLECTION_PATH, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    # Keep the parameters still wanted as they are (materials point at their IDs), drop the rest.
    wanted = {name for name, _ in COLLECTION_SCALARS + COLLECTION_VECTORS}
    scalars = [p for p in collection.get_editor_property("scalar_parameters") if str(p.get_editor_property("parameter_name")) in wanted]
    vectors = [p for p in collection.get_editor_property("vector_parameters") if str(p.get_editor_property("parameter_name")) in wanted]
    known = {str(parameter.get_editor_property("parameter_name")) for parameter in scalars + vectors}
    for name, value in COLLECTION_SCALARS:
        if name not in known:
            parameter = unreal.CollectionScalarParameter()
            parameter.set_editor_property("parameter_name", name)
            parameter.set_editor_property("default_value", value)
            scalars.append(parameter)
    for name, value in COLLECTION_VECTORS:
        if name not in known:
            parameter = unreal.CollectionVectorParameter()
            parameter.set_editor_property("parameter_name", name)
            parameter.set_editor_property("default_value", unreal.LinearColor(*value))
            vectors.append(parameter)
    collection.set_editor_property("scalar_parameters", scalars)
    collection.set_editor_property("vector_parameters", vectors)
    unreal.EditorAssetLibrary.save_loaded_asset(collection)
    unreal.log(f"Created {COLLECTION_PATH}")


def create_weather_map():
    target = keep_or_create(MAP_PATH, unreal.TextureRenderTarget2D, unreal.TextureRenderTargetFactoryNew())
    target.set_editor_property("size_x", MAP_SIDE)
    target.set_editor_property("size_y", MAP_SIDE)
    target.set_editor_property("render_target_format", unreal.TextureRenderTargetFormat.RTF_RGBA8)
    target.set_editor_property("clear_color", unreal.LinearColor(MAP_CALM, 0.0, 0.0, 0.0))
    target.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    target.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    target.set_editor_property("srgb", False)
    unreal.EditorAssetLibrary.save_loaded_asset(target)
    unreal.log(f"Created {MAP_PATH}")


def new_material(name):
    return replace(f"{FOLDER}/{name}", unreal.Material, unreal.MaterialFactoryNew())


def scalar(material, name, value, x, y):
    return expression(material, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def vector(material, name, value, x, y):
    return expression(material, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=unreal.LinearColor(*value))


def create_precipitation_material():
    material = new_material("M_VoxelPrecipitation")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("enable_responsive_aa", True)
    edit = unreal.MaterialEditingLibrary
    corner = expression(material, unreal.MaterialExpressionTextureCoordinate, -1500, -400, coordinate_index=0)
    seeds = {
        "SeedA": expression(material, unreal.MaterialExpressionTextureCoordinate, -1500, -320, coordinate_index=1),
        "SeedB": expression(material, unreal.MaterialExpressionTextureCoordinate, -1500, -240, coordinate_index=2),
    }
    phase = vector(material, "Phase", (0.0, 0.0, 0.0, 0.0), -1500, -160)
    box = vector(material, "Box", (3000.0, 3000.0, 2000.0, 0.0), -1500, -80)
    default_texture = unreal.load_asset("/Engine/EngineResources/Black.Black")
    position_inputs = {
        "Corner": corner,
        **seeds,
        "Phase": phase,
        "Box": box,
        "Velocity": vector(material, "Velocity", (0.0, 0.0, -900.0, 0.0), -1500, 0),
        "Amount": scalar(material, "Amount", 0.0, -1500, 80),
        "Width": scalar(material, "Width", 2.5, -1500, 160),
        "Length": scalar(material, "Length", 75.0, -1500, 240),
        "Flutter": scalar(material, "Flutter", 0.0, -1500, 320),
        "Time": expression(material, unreal.MaterialExpressionTime, -1500, 400),
        "Shelter": expression(material, unreal.MaterialExpressionTextureObjectParameter, -1500, 480, parameter_name="Shelter", texture=default_texture),
        "ShelterArea": vector(material, "ShelterArea", (0.0, 0.0, 1.0, 0.0), -1500, 560),
        "CameraZ": scalar(material, "CameraZ", 0.0, -1500, 640),
    }
    position = custom(material, PRECIPITATION_HLSL, "Precipitation", unreal.CustomMaterialOutputType.CMOT_FLOAT3, position_inputs, -900, 200)
    edit.connect_material_property(position, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    relative = expression(material, unreal.MaterialExpressionSubtract, -1100, -300)
    edit.connect_material_expressions(expression(material, unreal.MaterialExpressionWorldPosition, -1300, -340), "", relative, "A")
    edit.connect_material_expressions(expression(material, unreal.MaterialExpressionObjectPositionWS, -1300, -260), "", relative, "B")
    streak_inputs = {
        "Corner": corner,
        "Rel": relative,
        "Box": box,
        "Opacity": scalar(material, "Opacity", 0.3, -900, -220),
    }
    streak = custom(material, STREAK_HLSL, "Streak", unreal.CustomMaterialOutputType.CMOT_FLOAT1, streak_inputs, -500, -300)
    edit.connect_material_property(streak, "", unreal.MaterialProperty.MP_OPACITY)
    color = vector(material, "Color", (0.7, 0.75, 0.8, 1.0), -900, -120)
    light = scalar(material, "Brightness", 1.0, -900, -40)
    lit = expression(material, unreal.MaterialExpressionMultiply, -500, -100)
    edit.connect_material_expressions(color, "", lit, "A")
    edit.connect_material_expressions(light, "", lit, "B")
    edit.connect_material_property(lit, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {FOLDER}/M_VoxelPrecipitation")


def create_lightning_material():
    material = new_material("M_VoxelLightning")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    edit = unreal.MaterialEditingLibrary
    look = expression(material, unreal.MaterialExpressionVertexColor, -900, 0)
    inputs = {
        "Offset": expression(material, unreal.MaterialExpressionTextureCoordinate, -900, -100, coordinate_index=0),
        "Look": look,
        "Core": (look, "A"),
        "Color": vector(material, "Color", (0.87, 0.9, 1.0, 1.0), -900, 120),
        "Glow": scalar(material, "Glow", 0.0, -900, 220),
        "Reach": scalar(material, "Reach", 2.0, -900, 300),
        "ForkLight": scalar(material, "ForkLight", 1.0, -900, 380),
        "Spread": scalar(material, "Spread", 12.0, -900, 460),
    }
    glow = custom(material, LIGHTNING_HLSL, "Lightning", unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs, -400, 100)
    edit.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {FOLDER}/M_VoxelLightning")


def create_wetness_material():
    material = new_material("M_VoxelWetness")
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    edit = unreal.MaterialEditingLibrary
    weather_map = unreal.load_asset(MAP_PATH)
    inputs = {
        "WorldPos": expression(material, unreal.MaterialExpressionWorldPosition, -900, 0),
        "Map": expression(material, unreal.MaterialExpressionTextureObject, -900, 80, texture=weather_map),
        "MapArea": collection_value(material, "MapArea", -900, 160),
    }
    wet = custom(material, WETNESS_HLSL, "Wetness", unreal.CustomMaterialOutputType.CMOT_FLOAT1, inputs, -500, 100)
    edit.connect_material_property(wet, "", unreal.MaterialProperty.MP_OPACITY)
    edit.connect_material_property(vector(material, "WetColor", (0.0, 0.0, 0.0, 1.0), -500, -100), "", unreal.MaterialProperty.MP_BASE_COLOR)
    edit.connect_material_property(scalar(material, "WetRoughness", 0.12, -500, 300), "", unreal.MaterialProperty.MP_ROUGHNESS)
    edit.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    unreal.log(f"Created {FOLDER}/M_VoxelWetness")


def create_all():
    create_collection()
    create_weather_map()
    create_precipitation_material()
    create_lightning_material()
    create_wetness_material()


if __name__ == "__main__":
    try:
        create_all()
    finally:
        unreal.SystemLibrary.quit_editor()

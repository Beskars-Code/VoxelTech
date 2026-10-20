"""Creates the lighting asset with the editor closed, then quits.

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" "$PWD\\VoxelTech.uproject" -run=pythonscript -script="$PWD\\Tools\\assets\\setup_lighting_assets.py" -unattended -nosplash -nullrhi

It makes /Game/Lighting/MPC_Light: the sky's light as materials that draw their own color need it (the water), set every
frame by AVoxelSkyActor. light_collection.py says what it holds. Run it before setup_editor_assets.py and
setup_horizon_assets.py: the water materials read it.
"""

import os
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import light_collection  # noqa: E402


def keep_defined(collection, kind, make_parameter, defaults):
    """The parameters of `kind` ("vector_parameters" or "scalar_parameters") that `defaults` names: existing ones keep their
    ids (materials find them by id), missing ones are added by `make_parameter`, any others are dropped."""
    wanted = dict(defaults)
    kept = [p for p in collection.get_editor_property(kind) if str(p.get_editor_property("parameter_name")) in wanted]
    known = {str(p.get_editor_property("parameter_name")) for p in kept}
    for name, value in defaults:
        if name not in known:
            parameter = make_parameter(value)
            parameter.set_editor_property("parameter_name", name)
            kept.append(parameter)
    collection.set_editor_property(kind, kept)


def vector_parameter(value):
    parameter = unreal.CollectionVectorParameter()
    parameter.set_editor_property("default_value", unreal.LinearColor(*value))
    return parameter


def scalar_parameter(value):
    parameter = unreal.CollectionScalarParameter()
    parameter.set_editor_property("default_value", value)
    return parameter


def create_collection():
    collection = unreal.load_asset(light_collection.PATH) or unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        light_collection.NAME, light_collection.FOLDER, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    keep_defined(collection, "vector_parameters", vector_parameter, light_collection.VECTORS)
    keep_defined(collection, "scalar_parameters", scalar_parameter, light_collection.SCALARS)
    unreal.EditorAssetLibrary.save_loaded_asset(collection)
    unreal.log(f"Created {light_collection.PATH}")


try:
    create_collection()
finally:
    unreal.SystemLibrary.quit_editor()

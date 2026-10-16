"""Writes which material outputs and expression nodes this engine's Python API
exposes to Saved/MaterialPythonApi.txt.

Run headless when writing a material script (Tools/setup_editor_assets.py) and a
property or node is missing from `unreal`:

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" "$PWD\\VoxelTech.uproject" -run=pythonscript -script="$PWD\\Tools\\list_material_properties.py" -unattended -nosplash -nullrhi
"""

import os

import unreal

properties = sorted(name for name in dir(unreal.MaterialProperty) if name.startswith("MP_"))
expressions = sorted(name for name in dir(unreal) if name.startswith("MaterialExpression"))
path = os.path.join(unreal.Paths.project_saved_dir(), "MaterialPythonApi.txt")
with open(path, "w", encoding="utf-8") as out:
    out.write("Material properties:\n  " + "\n  ".join(properties) + "\n\n")
    out.write("Expression nodes:\n  " + "\n  ".join(expressions) + "\n")
unreal.log(f"Wrote {path}")

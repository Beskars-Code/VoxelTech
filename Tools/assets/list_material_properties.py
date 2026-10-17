"""Writes which material outputs and expression nodes this engine's Python API
exposes to Saved/Diagnostics/Materials/MaterialPythonApi.txt.

Run headless when writing a material script (Tools/assets/setup_editor_assets.py) and a
property or node is missing from `unreal`:

    & "Z:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\Win64\\UnrealEditor-Cmd.exe" "$PWD\\VoxelTech.uproject" -run=pythonscript -script="$PWD\\Tools\\assets\\list_material_properties.py" -unattended -nosplash -nullrhi
"""

import os

import unreal

properties = sorted(name for name in dir(unreal.MaterialProperty) if name.startswith("MP_"))
expressions = sorted(name for name in dir(unreal) if name.startswith("MaterialExpression"))
directory = os.path.join(unreal.Paths.project_saved_dir(), "Diagnostics", "Materials")
os.makedirs(directory, exist_ok=True)
path = os.path.join(directory, "MaterialPythonApi.txt")
with open(path, "w", encoding="utf-8") as out:
    out.write("Material properties:\n  " + "\n  ".join(properties) + "\n\n")
    out.write("Expression nodes:\n  " + "\n  ".join(expressions) + "\n")
unreal.log(f"Wrote {path}")

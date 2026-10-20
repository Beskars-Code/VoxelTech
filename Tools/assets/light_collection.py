"""MPC_Light, the sky's light as materials that draw their own color read it (the near and far water), shared by the
asset scripts: what the collection holds, and the nodes that read it. setup_lighting_assets.py makes the asset."""

import unreal

FOLDER = "/Game/Lighting"
NAME = "MPC_Light"
PATH = f"{FOLDER}/{NAME}"

# Vectors and what the collection holds before the game sets them: a clear noon. Colors are linear, in the units the lit
# scene is in, so a material's output lands in the same scale as a lit surface. AVoxelSkyActor sets them every frame
# next to what it hands the voxel lighting (Source/VoxelLightRendering):
# - TowardLight: xyz unit vector toward the light that lights the land (the sun by day, the night's light at night),
#   in Unreal world space.
# - LightColor: that light's illuminance on a surface facing it.
# - SkyAmbient: the open sky's illuminance at full sky light.
# - SkyShare (a scalar): how much of the sky the camera's place gets, 1 in the open and 0 under rock, so water seen from a
#   cave takes none of the sun, the sky's light or the sky's reflection.
VECTORS = [
    ("TowardLight", (0.3, 0.2, 0.93, 0.0)),
    ("LightColor", (6.0, 6.0, 6.0, 0.0)),
    ("SkyAmbient", (1.3, 1.5, 2.0, 0.0)),
]
SCALARS = [
    ("SkyShare", 1.0),
]


def load():
    collection = unreal.load_asset(PATH)
    if not collection:
        raise RuntimeError("Create MPC_Light with setup_lighting_assets.py before the water materials")
    return collection


def inputs(node, x, y):
    """One collection parameter node per parameter, by name (for a custom node's inputs); `node` makes material nodes."""
    collection = load()
    return {name: node(unreal.MaterialExpressionCollectionParameter, x, y + index * 80, collection=collection, parameter_name=name)
            for index, (name, _) in enumerate(VECTORS + SCALARS)}

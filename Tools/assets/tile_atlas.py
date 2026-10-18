"""Shared atlas inputs and padded tile sampling for material generators; importing creates no assets."""

import unreal


GLOW_STRENGTH = 3.0


TILE_ATLAS_HLSL = """
    // Interpolated tile numbers are rounded before choosing their row and column.
    float2 TileUV(float tile, float2 uv, float tilesPerRow, float tileRows, float fill)
    {
        tile = round(tile);
        float2 tiles = float2(tilesPerRow, tileRows);
        return float2(fmod(tile, tilesPerRow), floor(tile / tilesPerRow)) / tiles + saturate(uv) * (fill / tiles);
    }
    float4 SampleTile(Texture2D AtlasTexture, SamplerState AtlasSampler, float tile, float2 uv,
                      float2 dx, float2 dy, float tilesPerRow, float tileRows, float fill)
    {
        float2 scale = fill / float2(tilesPerRow, tileRows);
        return AtlasTexture.SampleGrad(AtlasSampler, TileUV(tile, uv, tilesPerRow, tileRows, fill), dx * scale, dy * scale);
    }
"""


def tile_inputs(node, texture_name, default_texture):
    """The existing atlas texture and its layout parameters."""
    inputs = {texture_name: node(unreal.MaterialExpressionTextureObjectParameter, -1200, -400,
                                 parameter_name="Tiles" if texture_name == "Tiles" else texture_name, texture=default_texture)}
    for index, (scalar, value) in enumerate([("TilesPerRow", 16.0), ("TileRows", 8.0), ("TileFill", 31.0 / 32.0)]):
        inputs[scalar] = node(unreal.MaterialExpressionScalarParameter, -1200, -250 + index * 80,
                              parameter_name=scalar, default_value=value)
    return inputs

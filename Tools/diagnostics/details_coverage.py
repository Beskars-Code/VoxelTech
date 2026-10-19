"""How much of the raised details really in view the details material draws, without the game.

The details of a face are drawn by M_VoxelDetails in a thin volume over it (crates/mesher/src/flat.rs): the GPU runs
the material only where a ray crosses that volume's geometry, then the material walks the ray down to the face
(DETAILS_HLSL in Tools/assets/setup_editor_assets.py). This script ports both and compares, for every point of one
top face, what the walk draws with what the eye would see there (the ray against the real detail columns), for a
camera 10 m away at several heights.

Scenes: flat ground (every neighbor flush), a terrace edge (open toward the camera) and a block standing alone.
Geometries: "before" is the shell with its 8-voxel overhang past open edges and no skirts, as it was until skirts
came; "now" is the shell over the face and a skirt down to it along each open edge.

    python -I Tools\\diagnostics\\details_coverage.py            (camera facing the edge)
    python -I Tools\\diagnostics\\details_coverage.py --yaw 35   (camera turned 35 degrees)

Detail heights are grass-like (mostly 1 voxel, a few 2) from a hash, not the real atlas. Keep the port in step with
DETAILS_HLSL and flat.rs when either changes.
"""
import argparse
import math

SHELL = 8.0
VOXELS = 31


def height(x, y):
    """A grass-like detail height per world texel: mostly 1, a few 2, the rest 0."""
    h = ((x * 73856093) ^ (y * 19349663)) & 0xFFFFFFFF
    h = (h * 2654435761 + 0x9E3779B9) & 0xFFFFFFFF
    h ^= h >> 15
    r = h / 4294967296.0
    return 2 if r < 0.04 else (1 if r < 0.6 else 0)


def owner(uv, own, beside, last):
    """VoxelBlend.Owner without blending: the tile at uv, past an edge a flush neighbor's, -1 for none."""
    ax, ay = math.floor(uv[0]), math.floor(uv[1])
    if ax == 0 and ay == 0:
        return own
    pu = 0.0 if ax == 0 else (beside[0] if ax > 0 else beside[1])
    pv = 0.0 if ay == 0 else (beside[2] if ay > 0 else beside[3])
    if abs(ax) + abs(ay) > 1:
        return last if min(pu, pv) >= 0 else -1.0
    return pu if ax != 0 else pv


def walk(local_uv, entry, view, beside, block):
    """DETAILS_HLSL's walk, at full fade: whether it draws a detail for a ray coming in at local_uv, entry deep."""
    if view[2] <= 0:
        return False
    vz = max(view[2], 0.001)
    dx, dy = -view[0] / vz * SHELL, -view[1] / vz * SHELL
    ox, oy = local_uv[0] * VOXELS - dx * entry, local_uv[1] * VOXELS - dy * entry
    drop = max(entry - 0.01 / max(math.hypot(dx, dy), 1e-3), 0.0) if entry > 0 else 0.0
    sx, sy = ox + dx * drop, oy + dy * drop
    cx, cy = math.floor(sx), math.floor(sy)
    stx, sty = (1 if dx >= 0 else -1), (1 if dy >= 0 else -1)
    ddx, ddy = 1.0 / max(abs(dx), 1e-5), 1.0 / max(abs(dy), 1e-5)
    nx = drop + ((cx + 1 - sx) if dx >= 0 else (sx - cx)) * ddx
    ny = drop + ((cy + 1 - sy) if dy >= 0 else (sy - cy)) * ddy
    tile, passed = 0.0, 0
    for _ in range(96):
        exit_drop = min(nx, ny, 1.0)
        tile = owner(((cx + 0.5) / VOXELS, (cy + 0.5) / VOXELS), 0.0, beside, tile)
        if tile >= 0:
            h = height(block[0] * VOXELS + cx, block[1] * VOXELS + cy)
            passed = h if h > 0 else passed
            if h / SHELL > 1 - exit_drop:
                return True
        if exit_drop >= 1:
            return False
        if nx < ny:
            nx += ddx
            cx += stx
        else:
            ny += ddy
            cy += sty
    return passed > 0 and tile >= 0


def scene(kind):
    """Top faces by block, each with its flush neighbors' tiles (+u, -u, +v, -v; -1 past an open edge)."""
    if kind == "single block":
        return {(0, 0): (-1.0, -1.0, -1.0, -1.0)}
    if kind == "terrace edge":
        return {(bu, bv): (0.0, 0.0, 0.0, -1.0 if bv == 0 else 0.0) for bu in range(-12, 13) for bv in range(0, 12)}
    return {(bu, bv): (0.0, 0.0, 0.0, 0.0) for bu in range(-12, 13) for bv in range(-12, 12)}


def block_at(x, y):
    return math.floor(x / VOXELS), math.floor(y / VOXELS)


def entry_before(faces, x, y):
    """Where the old geometry lets the ray in: only through a shell, which reached SHELL voxels past open edges."""
    for block, beside in faces.items():
        reach = [SHELL if side < 0 else 0.0 for side in beside]
        if (VOXELS * block[0] - reach[1] <= x <= VOXELS * block[0] + VOXELS + reach[0]
                and VOXELS * block[1] - reach[3] <= y <= VOXELS * block[1] + VOXELS + reach[2]):
            return block, (x - VOXELS * block[0]) / VOXELS, (y - VOXELS * block[1]) / VOXELS, 0.0
    return None


def entry_now(faces, x, y, q):
    """Where the volumes let the ray in: through the shell over a face, or else a skirt where it first comes over one."""
    dx, dy = q[0] - x, q[1] - y
    bx, by = block_at(x, y)
    step_x, step_y = (1 if dx >= 0 else -1), (1 if dy >= 0 else -1)
    next_x = ((bx + (step_x > 0)) * VOXELS - x) / dx if dx else math.inf
    next_y = ((by + (step_y > 0)) * VOXELS - y) / dy if dy else math.inf
    delta_x, delta_y = (VOXELS / abs(dx) if dx else math.inf), (VOXELS / abs(dy) if dy else math.inf)
    t = 0.0
    while t <= 1.0:
        if (bx, by) in faces:
            px, py = x + dx * t, y + dy * t
            u = min(max((px - VOXELS * bx) / VOXELS, 0.0), 1.0)
            v = min(max((py - VOXELS * by) / VOXELS, 0.0), 1.0)
            return (bx, by), u, v, t
        if next_x < next_y:
            t, next_x, bx = next_x, next_x + delta_x, bx + step_x
        else:
            t, next_y, by = next_y, next_y + delta_y, by + step_y
    return None


def in_view(faces, x, y, q):
    """Whether the eye ray from (x, y) on the shell's plane down to q on the face meets a detail column first: texel by
    texel, it does where its height leaving a texel of some face is below that texel's detail."""
    dx, dy = q[0] - x, q[1] - y
    cx, cy = math.floor(x), math.floor(y)
    step_x, step_y = (1 if dx >= 0 else -1), (1 if dy >= 0 else -1)
    next_x = ((cx + (step_x > 0)) - x) / dx if dx else math.inf
    next_y = ((cy + (step_y > 0)) - y) / dy if dy else math.inf
    delta_x, delta_y = (1 / abs(dx) if dx else math.inf), (1 / abs(dy) if dy else math.inf)
    while True:
        leave = min(next_x, next_y, 1.0)
        if block_at(cx, cy) in faces and height(cx, cy) > SHELL * (1 - leave):
            return True
        if leave >= 1.0:
            return False
        if next_x < next_y:
            next_x, cx = next_x + delta_x, cx + step_x
        else:
            next_y, cy = next_y + delta_y, cy + step_y


def coverage(kind, geometry, elevation, yaw, distance, samples):
    faces = scene(kind)
    target = (15.5, 15.5)
    camera = (target[0] + distance * math.sin(math.radians(yaw)), target[1] - distance * math.cos(math.radians(yaw)),
              distance * math.tan(math.radians(elevation)))
    truth = drawn = bare = extra = 0
    for i in range(samples):
        for j in range(samples):
            q = ((i + 0.5) * VOXELS / samples, (j + 0.5) * VOXELS / samples)
            t = (camera[2] - SHELL) / camera[2]
            x, y = camera[0] + (q[0] - camera[0]) * t, camera[1] + (q[1] - camera[1]) * t
            seen = in_view(faces, x, y, q)
            entry = entry_before(faces, x, y) if geometry == "before" else entry_now(faces, x, y, q)
            shown = False
            if entry is not None:
                block, u, v, depth = entry
                ex, ey = x + (q[0] - x) * depth, y + (q[1] - y) * depth
                view = (camera[0] - ex, camera[1] - ey, camera[2] - SHELL * (1 - depth))
                norm = math.sqrt(sum(c * c for c in view))
                shown = walk((u, v), depth, tuple(c / norm for c in view), faces[block], block)
            truth, drawn = truth + seen, drawn + (seen and shown)
            bare, extra = bare + (not seen), extra + (shown and not seen)
    return 100.0 * drawn / max(truth, 1), 100.0 * extra / max(bare, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--yaw", type=float, default=0.0, help="camera turn from facing the edge, degrees")
    parser.add_argument("--distance", type=float, default=310.0, help="camera distance in voxels (31 per block)")
    parser.add_argument("--samples", type=int, default=31, help="points per side of the face")
    options = parser.parse_args()
    elevations = [5, 8, 12, 20, 30, 45]
    print(f"Camera {options.distance / VOXELS:g} blocks away, yaw {options.yaw:g} degrees, by camera elevation: the share of the "
          "details really in view that the material draws, then (after /) the share of bare face where it draws one anyway.")
    print(f"{'scene':15} {'geometry':8} " + " ".join(f"{e:>9}d" for e in elevations))
    for kind in ["flat ground", "terrace edge", "single block"]:
        for geometry in ["before", "now"]:
            row = [coverage(kind, geometry, e, options.yaw, options.distance, options.samples) for e in elevations]
            print(f"{kind:15} {geometry:8} " + " ".join(f"{kept:4.0f}%/{extra:2.0f}%" for kept, extra in row))


if __name__ == "__main__":
    main()

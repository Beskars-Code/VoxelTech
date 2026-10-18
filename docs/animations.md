# Writing animations

How creatures move is a file in `definitions/animations/`, like blocks and creatures. A creature file names the animation it plays (`"animation": "voxeltech:humanoid"`), and several creatures can share one: players and, later, zombies play `humanoid`; pigs, cows and sheep share `quadruped`, llamas play `llama` (a neck that sways and swings down to graze), chickens `bird` (head bob, waddle, flapping in the air, pecking) and rabbits `hopper` (one hop per stride, built from `frac(stride)`; it assumes 1-block hops, so a hopper with another `stride` needs its own copy). A creature file's `stride` replaces its animation's, so longer legs share an animation without slipping. A new motion is a file edit, never code. Run the commands from the repository root.

## The loop

1. Change a file in `definitions/animations/` (or a creature's `parts` in `definitions/entities/`, see [entities.md](entities.md#parts)).
2. Check it: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`. A formula that names something unknown, a missing part or a broken formula fails here, with the file named.
3. Watch it: `cargo run -q --release --manifest-path crates/Cargo.toml -p blocktool -- animate voxeltech:player` plays the creature through its clips (`idle`, `walk`, `slow_walk`, `sideways`, `start_stop`, `jump`, `run_jump`, `look`, `swing`, `fly` when it can fly, and `crouch`, `place`, `eat` and `sit` when its animation shows that action) and saves each as a looping animated PNG, `Saved/Previews/Animations/voxeltech_player/animate_voxeltech_player_<clip>.png` (open it in a browser), seen from the front right and from the right side, over ground tiles that slide back as it walks (feet that slip show against them). Each clip also saves `..._frames.png`, six of its frames top to bottom, for viewers that do not play animated PNGs. It prints how long animating and posing took per step (a few microseconds).
4. To compare with how it was, copy `definitions/` somewhere under `Saved/` before the change, then add `--before <that copy>`: the old version plays on the left of each clip.
5. To see it in the game: publish, run `spacetime call --server local voxeltech sync_content`, and use the playtest check with `-VoxelPlaytestView=front` and `-VoxelPlaytestWalk` (see AGENTS.md).

## Format

```json
{
  "id": "voxeltech:humanoid",
  "stride": 1.75,
  "let": [
    "step = wave(stride)",
    "striding = walk * (1 - air) * (1 - fly)"
  ],
  "layers": [
    { "name": "look", "parts": { "head": { "pitch": "look_pitch", "yaw": "look_yaw" } } },
    {
      "name": "walk",
      "weight": "striding",
      "parts": {
        "right_leg": { "pitch": "38 * step", "offset": [0, "-1.6 * abs(step)", 0] },
        "right_shin": { "pitch": "-6 - 50 * max(0, wave(stride + 0.25))" }
      }
    }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `stride` | Blocks walked per stride (a step with each foot). The `stride` input goes up by 1 each time. Match the legs: a leg `L` blocks long (joint to sole) swinging `A` degrees each way plants its foot without slipping at a stride of about `4 * L * sin(A)`. |
| `let` | Optional named values, each `name = formula`, worked out in order: each sees the inputs and the values above it. Use them for a phase or weight several parts share. |
| `layers` | Groups of motions. Each part's motion is every layer's formulas times that layer's `weight`, added up, so layers blend: walking fades in as `walk` rises. |
| `layers[].name` | Unique, in lowercase letters, digits and underscores. |
| `layers[].weight` | Optional formula, 1 when left out. Weights eased by the inputs (`walk`, `air`, `fly`, `land`) blend layers smoothly. |
| `layers[].parts` | Motions by part name (the creature's parts, including the pieces below a `bend`). Every part named must exist in each creature that plays the animation. |

A part's motion, each a formula (or a plain number), any left out stays at rest:

| Channel | Meaning |
| --- | --- |
| `pitch` | Degrees about its left-right axis, raising its front: a hanging limb swings forward, a head looks up, a body leans back. A shin bends back with a negative pitch, a forearm forward with a positive one. |
| `yaw` | Degrees about its up axis, toward its right. |
| `roll` | Degrees about its front axis, tipping its top toward its right. A hanging limb's end swings to its left, so a right arm moves away from the body with a negative roll. |
| `offset` | `[front, up, right]` in voxels, moving its joint (a body bobbing). |

Each part turns on its joint (`pivot` in the creature file) and rides on its `parent`: a head on a body moves with the body's bob and lean, then turns on its own. Parts without a parent ride on the creature.

## Formulas

Numbers, names, `+ - * /` and parentheses: `-6 - 50 * max(0, lift)`. Dividing by 0 gives 0.

| Function | Gives |
| --- | --- |
| `wave(x)` | One full swing per 1: `sin(2 * pi * x)`. `wave(stride)` swings once per stride, `wave(stride + 0.25)` a quarter stride later, `wave(time / 3.6)` once every 3.6 seconds. |
| `sin(x)`, `cos(x)` | Of `x` in radians (`pi` is a name). |
| `abs(x)`, `sqrt(x)`, `frac(x)` | Distance from 0, square root (0 below 0), the part after the decimal point. |
| `min(a, b)`, `max(a, b)`, `clamp(x, low, high)` | `max(0, wave(...))` keeps only the forward half of a swing. |
| `lerp(a, b, t)` | From `a` at `t = 0` to `b` at `t = 1`. |
| `smooth(x)` | Eases from 0 at `x = 0` to 1 at `x = 1`, flat outside. |

## Inputs

The game (and blocktool's clips) works these out every frame from what the creature does, easing each so motions blend instead of jumping.

| Input | Meaning |
| --- | --- |
| `time` | Seconds since the creature appeared. For idle motions: breathing, a tail swishing. |
| `stride` | Strides walked. Runs backward while it walks backward. It never counts faster than at the creature's run speed: going faster (`/speed`, speed items), the feet slide. |
| `walk` | How fast it moves, from 0 standing to 1 at its walk speed (eased). |
| `side` | How much of its walking goes across where its body faces, eased: 1 straight to its right (D), -1 to its left (A), 0 ahead or back. Scale forward swings by `sqrt(1 - side * side)` and step out sideways by `abs(side)`. |
| `air` | 1 while off the ground (jumping, falling), 0 on it or flying (eased). |
| `rise` | Up or down speed in blocks per second: above 0 rising, below 0 falling (eased). |
| `fly` | 1 while flying (eased). |
| `land` | Jumps to between 0.2 and 1 on landing after a fall (deeper the faster it fell), fading to 0 in 0.4 seconds. |
| `look_pitch` | Degrees it looks up (below 0: down), at most 80. |
| `look_yaw` | Degrees its head turns right of where its body faces (below 0: left), at most 75. |
| `swing` | How far through an arm swing (breaking, placing, attacking), 0 to 1; 0 at rest. Each swing takes 0.3 seconds and repeats while it keeps working. |
| `seed` | From 0 to 1, fixed per creature, so a herd does not move in step: `wave(time / 3 + seed)`. |
| `crouch` | 1 while it crouches (the player holds Shift while not flying, and walks at 30% speed), eased. |
| `eat` | 1 while it eats (a pig grazing: its `graze` goal, `docs/creatures.md`), eased. |
| `place` | 1 while its arm swings place a block rather than break one, eased: the same `swing` drives a reach instead of a strike. |
| `sit` | 1 while it sits (its `sit` goal: cats, dogs, wolves, bears), eased. |

`crouch`, `eat`, `place` and `sit` are actions: things the game turns on and off. A new action is a name added to `ACTIONS` in `crates/content/src/animations/inputs.rs` and a bit in `EVoxelAction` (`Gameplay/VoxelGameplayCore.h`), set by whatever makes the creature do it; its formulas are a file edit like any other.

`walk` below 1 is walking slowly. Legs keep full steps from about 40% speed (`smooth(walk * 2.5)` in `humanoid`), so feet do not slip, while arm swing and twist fade toward a relaxed stroll.

The body turns by itself, not through formulas: walking, it turns at most 20 degrees toward where it walks and the legs step sideways for the rest (`side`); walking backward, it keeps facing forward and `stride` runs back; standing, it follows the head once the head turns more than 50 degrees. The hitbox never turns.

Animation runs only in the game and blocktool (`crates/animation`), never on the server, and never changes the game.

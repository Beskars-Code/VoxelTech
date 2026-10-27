# How creatures live

Creatures (pigs, wolves, birds, fireflies) live in the world by themselves: they appear around players, wander,
graze, sit, hop, fly between perches, look at players, run when hurt or bite back. All of it comes from each
creature file's `life` section; only a new kind of behavior needs code. This page covers the format, how the pieces
fit, and how to add a mob or a behavior. What a creature looks like and how it animates: `docs/entities.md` and
`docs/animations.md`.

## The `life` section

A creature with a `life` section lives by itself; one without (the player) never moves on its own.

```json
"life": {
  "health": 40,
  "temperament": "aggressive",
  "attack": { "damage": 15, "reach": 1.0, "every": 1.0 },
  "sight": 20,
  "goals": [
    { "goal": "wander", "weight": 3, "radius": 16 },
    { "goal": "sit", "weight": 1 },
    { "goal": "idle", "weight": 1 },
    { "goal": "look_around", "weight": 2 }
  ],
  "spawns": [
    { "ground": ["voxeltech:grass_block", "voxeltech:snow"], "biomes": ["voxeltech:taiga"], "group": [2, 4], "weight": 6 }
  ]
}
```

| Field | Meaning |
|---|---|
| `health` | The most health it has; a new one starts full. Players never see it (it lives in the server's private `creature_mind` table). One Minecraft health point is 5 here, like the player's 100: a pig has 50, a bare hand takes 5. |
| `temperament` | How it treats players. `passive`: runs away when hurt. `neutral`: fights back when hurt. `aggressive`: also hunts the players it sees. |
| `attack` | How it bites: `damage` (player health per bite), `reach` (blocks between its hitbox and the player's) and `every` (seconds between bites). Every temperament but `passive` needs one. |
| `sight` | Optional, 16 by default: how far it notices players, in blocks. An aggressive one hunts players it sees this far (with nothing solid between their eyes) and keeps after them up to 1.5 times as far; others look at them. |
| `category` | Optional, `animal` by default: which cap its natural spawns count against (`animal`, `monster`, `ambient` for birds and fireflies). |
| `goals` | What it does when nothing troubles it (below). |
| `spawns` | Optional: where it appears by itself (below). Without it, it comes only from its spawn egg (dogs, cats). |
| `drops` | Optional, nothing by default: what it gives when killed, entries written like a block's `drops` (`item`, `count` as a number or `[min, max]`, `chance`; [blocks.md](blocks.md#harvest-drops-fuel-and-what-it-opens)). |

Drops use the same entries as a block's: a cow's file has `"drops": [{ "item": "voxeltech:raw_beef", "count": [1, 3] }, { "item": "voxeltech:leather", "count": [0, 2] }]` (1 to 3 beef always, 0 to 2 leather), and a bird's `{ "item": "voxeltech:feather", "chance": 0.5 }` gives a feather half the time. Insects, cats, dogs, frogs and pandas drop nothing for now.

Players in creative mode or god mode cannot be hurt, so creatures never hunt them, and a hit from one scares even a
fighter off; invisible players go unnoticed (creative turns invisibility on). To see wolves and bears attack, play in
survival. At 0 health a player comes back at the world's spawn with every stat full and keeps what they carry.

### Goals

Each time a creature finishes what it was doing, it picks a goal at random by `weight` among those it can start where
it is (eating needs food under it, sitting needs ground). Every goal takes an optional `weight` (1 by default).

| Goal | What it does | Settings |
|---|---|---|
| `idle` | Stands still; hovers while flying. | `seconds` [short, long], default [2, 6] |
| `look_around` | Stands and looks at the nearest player it notices, or turns its head around. | `seconds`, default [2, 6] |
| `wander` | Walks (or hops) to a spot it can reach near home, back toward home when it strayed. | `radius` from home in blocks (12), `speed` times its walk speed (1) |
| `graze` | Eats (the `eat` action) where it stands on or in one of `on`: block IDs, variant IDs or block tags. | `on` (needed), `seconds` (default [4, 10]) |
| `sit` | Sits down (the `sit` action). | `seconds`, default [4, 10] |
| `fly_around` | Takes off and flies through `stops` spots near home, each `height` above the ground. | `radius` (12), `height` [low, high] (2 to 8), `speed` times its fly speed (1), `stops` (3) |
| `perch` | Flies to the top of one of `on` (any solid block when left out) near home and lands there. | `radius` (12), `on` |

`fly_around` and `perch` need a `fly_speed` in the creature's movement. Home is where the creature was born (its
`creature` row); fleeing and chasing take it away, and wandering brings it back.

`voxeltech:grazing` (`definitions/block_tags/voxeltech/grazing.json`) is a technical tag of what grass eaters eat.

### Gaits

A creature walks, unless its movement has `hops` (`"hops": { "length": 2.2, "rest": 0.9 }`): then it moves on the
ground in hops of at most `length` blocks, each a jump at its `jump_speed`, resting `rest` seconds before each
(shorter while it runs). Frogs, rabbits and birds hop. Flying goals fly. Fleeing and chasing use its `run_speed`.

### Spawn rules

Every two seconds the server tries a few spots 24 to 56 blocks from each online player. At a spot (a block open
above solid ground), every creature's rules that match it are weighed against each other by `weight`, and one group
appears. Each category stays under its cap within 64 blocks of the player (animals 10, monsters 6, ambient 8), and a
world stops natural spawning at 600 creatures (eggs may add up to 1000).

| Field | Meaning |
|---|---|
| `ground` | What it stands on: block IDs, variant IDs or block tags. Needed. |
| `biomes` | Optional: only in these biomes (from the world generator's climate map, the same as the game's). |
| `time` | Optional: `any` (default), `day` or `night` (the sun below the horizon). |
| `group` | Optional: how many appear together, [few, many] (1 to 8), default [1, 1]. |
| `weight` | Optional, 1 by default. |
| `near` | Optional: only within `within` blocks (1 to 16) of one of `blocks`, such as frogs near water. |

Creatures that appeared by themselves go once no online player is within 128 blocks, out of everyone's sight, and
when the last player leaves; ones from spawn eggs stay.

## How it runs

```text
definitions/entities/*.json (life)  ->  crates/content (Life, Goal, SpawnRule)
                                              |
server timer, 5 times a second  ->  spacetimedb/src/creatures/think.rs  ->  crates/behavior::think
                                              |                                 (goals, paths, reactions)
                       creature_route (public)  +  creature_mind (private)
                                              |
            game: UVoxelCreaturesSubsystem -> AVoxelCreatureActor -> crates/movement::sample (through the bridge)
```

- **The brain** (`crates/behavior`) decides: it reads the world only through its `Senses` trait (blocks and the
  players in the world) and returns a plan (a route plus what to do at its end) and bites. It stores nothing; the
  caller does. The server module runs it today; a separate trusted program could run the same code and send the
  plans to the server instead.
- **Routes** (`crates/movement/src/route.rs`): a plan's route is a start time, a gait, a speed and up to 24 points.
  `movement::sample` gives where a creature is on its route at any moment: the game moves and animates every creature
  from it, and the server reads positions with the same function. So the server writes only when a creature changes
  its mind, never positions every frame.
- **The server** (`spacetimedb/src/creatures/`): `think.rs` runs the creatures due to think, at most 64 per run, and
  only those within 96 blocks of an online player (like Minecraft's simulation distance); a calm creature thinks every
  few seconds, a fleeing or chasing one a few times a second, an aggressive one at least every second to notice
  players. `senses.rs` reads blocks through a cache of the sections read in that run (a section row holds all its
  blocks). `spawning.rs` runs natural spawns and departures every two seconds. `attack.rs` is `attack_creature`, a
  player's hit (reach 5.5 blocks; a creature cannot be hurt again for half a second). A dead creature tips over and
  goes 1.5 seconds later; drops will fall where `think.rs` removes it.
- **The game** (`Source/VoxelTech/*/Creatures/`): each actor follows its route row every frame, fades a small jump
  between an old route and a new one, looks where it goes or at the player it watches, plays a bite's swing when
  `bites` rises, flashes red when `hurts` rises (the `Hurt` parameter of `M_VoxelEntity`) and tips over when `dying`.
  Left click on a creature (nearer than any block) calls `attack_creature`; the look-at panel describes it. A
  creature out of view and more than 12 blocks from the camera is hidden (no drawing, no moving; it checks
  4 times a second whether it came back into view); one in view beyond 48 blocks moves 20 times a second instead of
  every frame (`EVoxelCreatureDetail`). A whole body is one mesh drawn in one draw, whatever its
  parts: `UVoxelCreatureMeshComponent` holds every part's voxels with their part's number, and each frame sends the
  parts' placements to the graphics card, where `FVoxelCreatureVertexFactory` (`Source/VoxelCreatureRendering/`,
  shader `Shaders/Private/VoxelCreatureVertexFactory.ush`) moves each vertex by its part, then by the body's own
  transform, with last frame's placements for motion vectors. It compiles only for materials marked "Used with
  Geometry Cache", which `M_VoxelEntity` is (`Tools/assets/setup_editor_assets.py entity`).

## Adding things

- **A new mob** is a creature file with a `life` section and its spawn egg (`docs/entities.md`). No code.
- **A new goal** (swim, dig, follow a player holding food): a variant of `content::Goal` with its settings and checks
  (`crates/content/src/entities/life.rs`), a file in `crates/behavior/src/goals/` with its `start` (and `carry_on`
  when it changes its mind while it runs), and its line in `goals/mod.rs`. Creature files then list it.
- **A new temperament or reaction** (shy creatures that run on sight, tame ones): a variant of
  `content::Temperament`, and its lines in `crates/behavior/src/reactions/mod.rs` (`settle` for what it feels when,
  `hurt` for a hit); a new way of acting on a feeling is a file beside `flee.rs` and `fight.rs`.
- **A new gait** (swimming): a variant of `movement::Gait` and its leg in `route.rs`, `RouteGait` on the server, and
  the bridge's number.
- **A new spawn condition** (light level): a field of `SpawnRule` and its check in `crates/behavior/src/spawning.rs`.
- **A boss**: its own goals for its attacks, and later phases as goals that start below some health.

Look at a new motion with `blocktool animate` (its `sit` and `swing` clips show sitting and biting).

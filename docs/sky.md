# Sky

How day and night work, a world's `sky` section, and `/time`. Run the commands from the repository root.

## How it works

- **One clock for everyone.** The time of day and the moons are a pure function of the world's `sky` section, the UTC time and the server's `world_clock` row (`crates/sky`). Every game computes them itself; the server sends nothing per frame, and computes them too when a player types `/time`. Each game uses its computer's UTC clock, the same known gap as the weather (`docs/weather.md`).
- **The sun** rises in the east, crosses the south and sets in the west, on a tilted circle worked out from the world's `daylight` and `noon_height`. Unreal's sky atmosphere colors sunrise and sunset and darkens the sky once it sets; the volumetric clouds follow, and the voxel lighting lights the land from the same sun (`docs/lighting.md`).
- **A moon stands where its phase puts it**, as the real moon does: it trails the sun by its age, a full turn per cycle. A full moon rises at sunset and is up all night; a half moon is up half the night (the first quarter in the evening, the last quarter in the morning); a crescent shows only near dusk or dawn; a new moon crosses the sky with the sun and cannot be seen, so that night is the darkest. Its lit side always faces the sun, and its light (the atmosphere's second light) grows with how much of it is lit.
- **A night is named after its moon's phase at midnight**, one of 8: new, waxing crescent, first quarter, waxing gibbous, full, waning gibbous, last quarter, waning crescent. With `"cycle_days": 8`, each night shows the next phase.
- **Night stays night, but readable.** At night the moon's light (the atmosphere's second light) comes from the first moon while it is up and lit, and faintly from high above on any night (starlight and the night sky's glow, `voxel.Sky.NightLight`, a share of the sun's light: 0.012, plus 0.02 under a full moon). The atmosphere scatters it into a dark blue night sky; at night the open sky's light is `voxel.Sky.NightSkyLight` (8) times the night's light, because night light comes from the whole sky, so the sides and undersides of things are not black (the sky light levels keep it out of caves). The glow from above is a wide light (40 degrees), so a moonless night casts soft shadows; as the moon gives more of the light, it narrows to the moon's size and its shadows sharpen. Fog glows in the open sky's light in color (`GetDaylightColor`: the sun's through the air, nearly white high up and red as it sets, plus the night's), so far land fades into a red dusk instead of a grey haze. Exposure is lowered as daylight fades (`voxel.Sky.NightExposure`, -1 stop), so auto-exposure does not brighten a night back to day and torches still read as lights. Storms darken the sky further (the weather tells the sky how dark), and lightning flashes it.
- **Unreal's own pieces:** the sky atmosphere with the sun and the moon as its two lights, volumetric clouds lit by both, the sun's light shafts (god rays), and the CelestialVault plugin's art: its moon material and texture, its catalog of the brightest stars, and its Milky Way dome (a sky material that also draws the atmosphere and the sun's disc). CelestialVault needs the DaySequence plugin; we use neither one's time-of-day actor. The sky light stays off (intensity 0, no real-time capture): the land's light is the voxel lighting's.

## A world's sky (`sky` in `definitions/worlds/*.json`)

```json
"sky": {
  "day_minutes": 60, "daylight": 0.67, "noon_height": 62,
  "moons": [ { "name": "Moon", "cycle_days": 8, "size": 1.4 } ],
  "clock_icon": "voxeltech:clock"
}
```

| Field | Meaning |
| --- | --- |
| `day_minutes` | Real minutes in one day and night (1 to 1440). |
| `daylight` | Share of the day the sun is up (0.5 to 0.9). Terra's 0.67 gives about 40 minutes of day and 20 of night. |
| `noon_height` | How high the sun stands at noon, in degrees above the horizon (10 to 90). |
| `moons` | Optional, any number: `name`, `cycle_days` (days from one new moon to the next, 1 to 1000) and `size` (how wide it looks, 0.05 to 20 degrees; Earth's moon is about 0.5). The first moon lights the night and is the one `/time moon` uses. |
| `clock_icon` | The icon screens show beside the time of day (`definitions/icons/`). |

A world without `sky` keeps the level's fixed sun and has no moon or stars. Check the files with `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`; after a change, publish and run `spacetime call --server local voxeltech sync_content`.

## `/time`

- `/time` tells anyone the time, day or night, each moon's phase and how much of it is lit, and the sunrise and sunset times.
- `/time set <sunrise|noon|sunset|midnight|hh:mm>` (operators) jumps forward to the next time the clock shows that, for everyone.
- `/time moon <new|first|full|last>` (operators) jumps forward to the next time the first moon is best seen in that phase: midnight for a new (the darkest night) or full moon, an hour after sunset for a first quarter, an hour before sunrise for a last quarter.

The clock only jumps forward, so the moons keep going through their phases in order. A moment passed less than 5 minutes ago on the clock still counts as now, so sending the same command twice does not jump a whole day.

## In the game

- `UVoxelSkySubsystem` (`Source/VoxelTech/*/Sky/`) builds the sky from the server's definitions, reads `world_clock`, and shows the sky for each frame. `GetDaylight` (how brightly the open sky lights things, as a share of the day's) comes from the same numbers as the lights, so rain, snow and fog, which light themselves, match the land. The land and the far terrain are lit by the voxel lighting from the numbers below; the far water reads them from `MPC_Light`.
- `GetUnderRock` says how far the camera is under rock, from 0 under the open sky to 1 deep in a cave, like Minecraft shader packs' `eyeBrightnessSmooth`. It is 0 when the sky reaches the camera's block (no opaque block is loaded above it, as the sky's light passes leaves and other see-through blocks: the look panel's "Sky open"), else the share of 8 blocks 16 blocks around it, at its height, that the sky does not reach either, so a roof or an overhang is not rock; those inside rock (the cliff beside an overhang) do not count, and with none left it is 1; it eases with a half-life of 0.5 s. `IsUnderRock` turns on above 0.75 and off below 0.25, so what switches on it does not flap at a cave's mouth. Under rock the fog turns into a black cave fog (`docs/weather.md`), and every received column of near land is drawn instead of only those within 384 m, so a long cave never opens onto the far terrain, which has no underside.
- `AVoxelSkyActor` turns the level's sun, adds the moon's light, the moons (`UVoxelMoonComponent`), the stars (`UVoxelStarsComponent`) and the Milky Way, and owns the light's numbers and the exposure (below). Only one of the sun and the moon's light leads at a time: it is the main light for translucency and fog (`ForwardShadingPriority`), so Unreal never warns about competing directional lights.
- `voxel.Sky.Hour <0 to 24>` holds the sky at that hour of the clock's current day on this machine only, for tests (`-1` follows the clock again). Playtests hold noon so captures compare between runs: `-VoxelPlaytestTime=hh:mm` holds another hour, `-VoxelPlaytestTime=clock` follows the world's clock (use it with `/time`).

## The light on the land

`AVoxelSkyActor` works out the light's numbers every frame (`HandLight`) and gives them to the voxel lighting (`UVoxelLightingSubsystem`, `docs/lighting.md`) and, for the water, to the parameter collection `MPC_Light` (`TowardLight`, `LightColor`, `SkyAmbient`). Unreal's own sun and moon lights have diffuse and specular scale 0 and cast no shadows, so they light only the sky, the clouds, the fog's glow and the sun's light shafts.

- **One light casts the shadows.** The sun while its height (sine) is above -0.02, then the night's light (the first moon while it is up and lit, and the glow from above). Its width is the softness of the shadows: the sun's half angle is `voxel.Sky.SunRadius` (1.5 degrees); the night's is half its width, 20 degrees on a moonless night, narrowing to the moon's size as the moon gives more of the light. A world without a `sky` section keeps the level's sun as it stands.
- **The sun's color** is its light through the air (nearly white high up, red as it sets) times a golden-hour warmth: low in the sky the light turns orange by `voxel.Sky.GoldenWarmth` (0.85), fading out once the sun stands about 24 degrees up. `voxel.Sky.GoldenExposure` (0.6 stops) raises the exposure while the sun is low, so auto-exposure does not turn a golden-hour sky navy.
- **The sky's color** at golden hour is tinted too: `AVoxelSkyActor::TintSky` multiplies the sky atmosphere's luminance by a pink and lavender tint (1, 0.82, 0.88) in proportion to `voxel.Sky.GoldenSky` (0.8) and how deep in the golden hour the sun is, so the sky does not stay blue while the land turns gold. It is white when the sun is high and at night, and it changes the atmosphere only when the tint moves by 0.01.
- **The open sky's light** (shade) is `voxel.Sky.Ambient` (0.25) of the sun's light times the daylight, dimmed in storms and brightened by lightning flashes. Its color follows the sun's height: blue white by day, peach and lavender at golden hour, purple at dusk, deep blue at night.
- **Block light** at level 15 is `voxel.Sky.BlockLight` (1.2) times the level's sun intensity, the same at every hour. The night's lowered exposure lets it read as light.
- **The grade** is the post process the actor owns: exposure (storms, night, golden hour and flashes), saturation (`voxel.Sky.Saturation`, 1.12 in fair weather; storms and night dull it), contrast (`voxel.Sky.Contrast`, 1.08) and bloom (`voxel.Sky.Bloom`, 1.1). The sun's light shafts over the sky behind trees and hills are `voxel.Sky.GodRays` (0.7).

## Looking at it

One run takes every view (about 4 seconds each after the game starts), into `Saved\Screenshots\Captures\sky\sky_<shot>.png`:

```powershell
powershell -File Tools\playtest_capture.ps1 -Name sky -Settle 8 -Shots ("noon 12:00 64,256,64,90,10;" +
    "sunset 19:58 64,256,64,180,5;" +
    "newmoon clock 64,256,64,90,8 /time moon new;" +
    "firstquarter clock 64,256,64,135,25 /time moon first;" +
    "fullmoon clock 64,256,64,90,12 /time moon full")
```

- `noon` and `sunset` hold the hour on this machine only; the moon shots move the server's clock forward (`/time moon`) and follow it (`clock`).
- `newmoon` is the darkest night: tree sides and far land should read as dark shapes, not black cutouts.
- `firstquarter` faces south-west in the evening; `fullmoon` and `newmoon` face south at midnight.

For the light on the land (golden hour, dawn, shadows, the debug views) use the look capture in `docs/lighting.md`.

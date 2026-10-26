# Sky

How day and night work, a world's `sky` section, and `/time`. Run the commands from the repository root.

## How it works

- **One clock for everyone.** The time of day and the moons are a pure function of the world's `sky` section, the UTC time and the server's `world_clock` row (`crates/sky`). Every game computes them itself; the server sends nothing per frame, and computes them too when a player types `/time`. Each game uses its computer's UTC clock, the same known gap as the weather (`docs/weather.md`).
- **The sun** rises in the east, crosses the south and sets in the west, on a tilted circle worked out from the world's `daylight` and `noon_height`. Unreal's sky atmosphere colors sunrise and sunset and darkens the sky once it sets; the voxel sky draws the sun itself and the clouds (see What the sky draws), and the voxel lighting lights the land from the same sun (`docs/lighting.md`).
- **A moon stands opposite the sun**, as in Minecraft: on the sun's circle, straight across from it, so it rises as the sun sets, is highest at midnight and sets as the sun rises, whatever its phase. Its phase follows its own `cycle_days` and only says how much of it is lit: a full moon is a whole disc, a new moon cannot be seen (so that night is the darkest), and in between it waxes and wanes. Further moons stand further along the circle, 20 degrees apart (`MOON_SPACING` in `crates/sky`), so they never cover each other. A moon's light (the atmosphere's second light) grows with how much of it is lit.
- **A night is named after its moon's phase at midnight**, one of 8: new, waxing crescent, first quarter, waxing gibbous, full, waning gibbous, last quarter, waning crescent. With `"cycle_days": 8`, each night shows the next phase.
- **Night stays night, but readable.** At night the moon's light (the atmosphere's second light) comes from the first moon while it is up and lit, and faintly from high above on any night (starlight and the night sky's glow, `voxel.Sky.NightLight`, a share of the sun's light: 0.012, plus 0.02 under a full moon). The atmosphere scatters it into a dark blue night sky; at night the open sky's light is `voxel.Sky.NightSkyLight` (8) times the night's light, because night light comes from the whole sky, so the sides and undersides of things are not black (the sky light levels keep it out of caves). The glow from above is a wide light (40 degrees), so a moonless night casts soft shadows; as the moon gives more of the light, it narrows to the moon's size and its shadows sharpen. Fog glows in the open sky's light in color (`GetDaylightColor`: the sun's through the air, nearly white high up and red as it sets, plus 0.3 of the night's light in the moon's blue, (0.55, 0.65, 1)), so far land fades into a red dusk instead of a grey haze, and does not glow white at night. Exposure is lowered as daylight fades (`voxel.Sky.NightExposure`, -1 stop), so auto-exposure does not brighten a night back to day and torches still read as lights. Storms darken the sky further (the weather tells the sky how dark), and lightning flashes it.
- **Unreal's own pieces that stay:** the sky atmosphere with the sun and the moon as its two lights (it gives the sky its colors; the sun's own disc is turned off, `AtmosphereSunDiskColorScale` black on the sun, because the voxel sky draws the sun), the height fog, the sun's light shafts (god rays), and the CelestialVault plugin's Milky Way dome (a sky material that also draws the atmosphere). CelestialVault needs the DaySequence plugin; we use neither one's time-of-day actor. The game's C++ no longer depends on CelestialVault (its moon and catalog stars are not used any more); the plugin stays enabled for the dome's content. The sky light stays off (intensity 0, no real-time capture): the land's light is the voxel lighting's.
- **The voxel sky draws the rest:** the sun and moons as balls of cubes, the stars, the aurora over cold places, and the blocky clouds that replace Unreal's volumetric clouds in all weather (What the sky draws, below). Like the clock, all of it is a pure function of the world's seed, `sky` section, clock and weather, with no client state, so every player sees the same sky.

## A world's sky (`sky` in `definitions/worlds/*.json`)

```json
"sky": {
  "day_minutes": 60, "daylight": 0.67, "noon_height": 62,
  "moons": [ { "name": "Moon", "cycle_days": 8, "size": 6 } ],
  "clock_icon": "voxeltech:clock"
}
```

| Field | Meaning |
| --- | --- |
| `day_minutes` | Real minutes in one day and night (1 to 1440). |
| `daylight` | Share of the day the sun is up (0.5 to 0.9). Terra's 0.67 gives about 40 minutes of day and 20 of night. |
| `noon_height` | How high the sun stands at noon, in degrees above the horizon (10 to 90). |
| `moons` | Optional, up to 7 drawn: `name`, `cycle_days` (days from one new moon to the next, 1 to 1000) and `size` (how wide it looks, 0.05 to 20 degrees; Earth's moon is about 0.5, and Terra's is 6 so that the cubes it is drawn with read). The first moon lights the night (its size is also how soft its shadows are: Terra's 6 degree moon casts soft ones) and is the one `/time moon` uses. `voxel.Sky.MoonSize` (0, which keeps the world's) draws every moon that wide on this machine, to try a size. |
| `clock_icon` | The icon screens show beside the time of day (`definitions/icons/`). |

A world without `sky` keeps the level's fixed sun and has no moon or stars. Check the files with `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`; after a change, publish and run `spacetime call --server local voxeltech sync_content`.

## `/time`

- `/time` tells anyone the time, day or night, each moon's phase and how much of it is lit, and the sunrise and sunset times.
- `/time set <sunrise|noon|sunset|midnight|hh:mm>` (operators) jumps forward to the next time the clock shows that, for everyone.
- `/time moon <new|first|full|last>` (operators) jumps forward to the next midnight whose first moon is in that phase, when the moon stands highest (a new moon gives the darkest night).

The clock only jumps forward, so the moons keep going through their phases in order. A moment passed less than 5 minutes ago on the clock still counts as now, so sending the same command twice does not jump a whole day.

## In the game

- `UVoxelSkySubsystem` (`Source/VoxelTech/*/Sky/`) builds the sky from the server's definitions, reads `world_clock`, and shows the sky for each frame. `GetDaylight` (how brightly the open sky lights things, as a share of the day's) comes from the same numbers as the lights, so rain, snow and fog, which light themselves, match the land. The land and the far terrain are lit by the voxel lighting from the numbers below; the far water reads them from `MPC_Light`.
- `GetUnderRock` says how far the camera is under rock, from 0 under the open sky to 1 deep in a cave, like Minecraft shader packs' `eyeBrightnessSmooth`. It is 0 when the sky reaches the camera's block (no opaque block is loaded above it, as the sky's light passes leaves and other see-through blocks: the look panel's "Sky open"), else the share of 8 blocks 16 blocks around it, at its height, that the sky does not reach either, so a roof or an overhang is not rock; those inside rock (the cliff beside an overhang) do not count, and with none left it is 1; it eases with a half-life of 0.5 s. `IsUnderRock` turns on above 0.75 and off below 0.25, so what switches on it does not flap at a cave's mouth. Under rock the fog turns into a black cave fog (`docs/weather.md`), and every received column of near land is drawn instead of only those within 384 m, so a long cave never opens onto the far terrain, which has no underside.
- `AVoxelSkyActor` turns the level's sun, adds the moon's light and the Milky Way, owns the light's numbers and the exposure (below), and hands the sun, moons, stars, aurora and clouds to the voxel sky (`FVoxelSkyDrawing`, What the sky draws, below). Only one of the sun and the moon's light leads at a time: it is the main light for translucency and fog (`ForwardShadingPriority`), so Unreal never warns about competing directional lights.
- `voxel.Sky.Hour <0 to 24>` holds the sky at that hour of the clock's current day on this machine only, for tests (`-1` follows the clock again). Playtests hold noon so captures compare between runs: `-VoxelPlaytestTime=hh:mm` holds another hour, `-VoxelPlaytestTime=clock` follows the world's clock (use it with `/time`).

## The light on the land

`AVoxelSkyActor` works out the light's numbers every frame (`HandLight`) and gives them to the voxel lighting (`UVoxelLightingSubsystem`, `docs/lighting.md`) and, for the water, to the parameter collection `MPC_Light` (`TowardLight`, `LightColor`, `SkyAmbient`). Unreal's own sun and moon lights have diffuse and specular scale 0 and cast no shadows, so they light only the sky, the fog's glow and the sun's light shafts. The voxel sky's clouds take their light from the same numbers (`FVoxelLightParams::Clouds`).

- **One light casts the shadows.** The sun while its height (sine) is above -0.02, then the night's light (the first moon while it is up and lit, and the glow from above). Its width is the softness of the shadows: the sun's half angle is `voxel.Sky.SunRadius` (1.5 degrees); the night's is half its width, 20 degrees on a moonless night, narrowing to the moon's size as the moon gives more of the light. A world without a `sky` section keeps the level's sun as it stands.
- **The sun's color** is its light through the air (nearly white high up, red as it sets) times a golden-hour warmth: low in the sky the light turns orange by `voxel.Sky.GoldenWarmth` (0.85), fading out once the sun stands about 24 degrees up. `voxel.Sky.GoldenExposure` (0.6 stops) raises the exposure while the sun is low, so auto-exposure does not turn a golden-hour sky navy.
- **The sky's color** at golden hour is tinted too: `AVoxelSkyActor::TintSky` multiplies the sky atmosphere's luminance by a pink and lavender tint (1, 0.82, 0.88) in proportion to `voxel.Sky.GoldenSky` (0.8) and how deep in the golden hour the sun is, so the sky does not stay blue while the land turns gold. It is white when the sun is high and at night, and it changes the atmosphere only when the tint moves by 0.01.
- **The open sky's light** (shade) is `voxel.Sky.Ambient` (0.2) of the sun's light times the daylight, dimmed in storms and brightened by lightning flashes. Its color follows the sun's height: blue white by day, peach and lavender at golden hour, purple at dusk, deep blue at night.
- **Block light** at level 15 is `voxel.Sky.BlockLight` (1.2) times the level's sun intensity, the same at every hour. The night's lowered exposure lets it read as light.
- **The grade** is the post process the actor owns: exposure (storms, night, golden hour and flashes), saturation (`voxel.Sky.Saturation`, 1 in fair weather; storms dull it, and at night it is times 0.6), a night color (at night the grade turns cooler and paler, as shader packs paint moonlight: the color gain moves toward (0.88, 0.94, 1.08)), contrast (`voxel.Sky.Contrast`, 1.08) and bloom (`voxel.Sky.Bloom`, 1.1). The sun's light shafts over the sky behind trees and hills are `voxel.Sky.GodRays` (0.7).

## What the sky draws

The sun, the moons, the stars, the aurora, the clouds and the haze over far land are drawn by the voxel sky pass (`FVoxelSkyPass`, `Source/VoxelSkyRendering/`, shaders `Shaders/Private/VoxelSky*`), not by Unreal. It hooks the renderer's post-opaque step (`RegisterPostOpaqueRenderDelegate`): after Unreal's sky atmosphere and height fog, before the water, translucency and the sun's light shaft bloom, so the sun and the gaps between clouds feed the god rays and the water draws over it. A scene view extension (`Render/VoxelSkyExtension`) tells it which views belong to its world. `voxel.Sky.Draw 1` turns it on (0 leaves only Unreal's sky).

On the game side `FVoxelSkyDrawing` (`Source/VoxelTech/*/Sky/VoxelSkyDrawing.*`, with `VoxelSkyCloudsOf`) builds the pass's numbers every frame from the sky actor's light and the weather (`FVoxelSkyParams`: `FVoxelSkyBody`, `FVoxelSkyStars`, `FVoxelSkyAurora`, `FVoxelSkyClouds`, `FVoxelSkyHaze`). `AVoxelSkyActor` owns it and hands it the numbers after `HandLight`, so the sky stays the one owner of the light.

- **The sun and the moons** are balls of cubes far away (every ray to one is parallel), tipped so that three faces of each cube show. The sun's cubes glow, 5 times as bright as a white block in its light; it is `voxel.Sky.SunSize` (8) degrees wide and turns slowly. A moon's cubes are gray rock with some darker ones for craters, lit from the side its phase puts the sun (from behind at new moon, from its west side while waxing, from the camera's side when full), with a faint glow on its dark side. A moon is as wide as its world's `sky` section says (`voxel.Sky.MoonSize` tries another size). Each has a glow around it, and a moon's grows with how much of it is lit.
- **The stars** are thousands of points on a grid over the six faces of a cube around the turning sky (420 cells across a face, 6 percent of the cells hold one): a few bright and many faint, from blue white to orange, each twinkling a little and fading toward the horizon. They turn with the sky's vault (the Milky Way dome) about the pole. They follow the night: not shown while the sun stands above the horizon, full once its height (sine) is -0.12. `voxel.Sky.Stars` (1) scales them (0 hides them).
- **The aurora** is curtains of light between 1400 and 3600 blocks above the camera, along wavy lines that drift with the world's clock, green at the bottom and fading to purple higher up, with fine vertical rays. It shows only at night and only over cold places: it starts below the weather's temperature 0.3 (0 C) and is full at 0.18 (-6 C), where the camera is; storms hide it. `voxel.Sky.Aurora` (1) scales it (0 hides it).
- **The clouds** are rounded blocks on a grid of 24-block cells at one height (`voxel.Sky.CloudHeight`: their bottom is 560 blocks up, 380 above Terra's sea, so only its highest peaks reach them; 14 blocks thick, 10 more in a storm). Neighboring cells merge into one cloud, and the edges are rounded and soft. They replace Unreal's volumetric clouds in all weather (`UVoxelFogAndCloudsComponent` only hides the level's). Which cells hold a cloud is a pure function of the cell, the world's seed and the coverage (`VoxelSkyCloudField.ush`), and the wind carries the pattern at 1.2 blocks per second east and 0.35 south from the world's clock. The coverage starts at `voxel.Sky.ClearClouds` (0.15) of the cells and grows with the cube of the weather's cloud amount, so clear weather (0.3) keeps about 17 percent, overcast (0.85) about two thirds, rain (0.95) nearly closes the deck and a thunderstorm (1) closes it. They are lit by the open sky from above (tops brighter, undersides grayer) and by the sun or the moon through the cloud toward it, with silver edges toward the sun; storms darken them, and at night they take less of the raised night sky light. Far clouds fade into the sky from 1200 to 3200 blocks. They also shade the ground (`docs/lighting.md`).

- **The haze** (`Shaders/Private/VoxelSkyHaze.ush`) is the air between the camera and far land: land keeps exp(-k s³) of its light, s going from 0 at the camera to 1 at the far terrain's reach, so it stays crisp for the first third of the way, fades gently after, and keeps 3% at the reach, which hides where far terrain ends. What takes the land's place is Unreal's sky atmosphere in that very direction, read from its sky view lookup table (what the material node SkyAtmosphereViewLuminance reads): the sky above the horizon, its hazy ground below it. So hills fade into the sky behind them, blue at noon and gold toward a low sun, with no band, and from high up the haze has no edge, as it builds up from the camera. Below the horizon the sky dome draws a darker ground of its own; the pass paints the atmosphere's there too, where it sees that ground, so land meets it at the reach. The weather's fog component works the haze out (`UVoxelFogAndCloudsComponent::ApplyHaze`: the far terrain's reach; none under rock or with far terrain off, and less as the weather's own fog thickens from 0.1 to 0.4, since thick fog already hides far land in its own color and the sky's haze over it would bring the land back as bluish silhouettes) and hands it over with the weather (`FVoxelSkyWeather::Haze`); the weather's own fog (mist, rain, dust) is still Unreal's height fog (`docs/weather.md`).

Known gaps: from about 800 m up, a thin dark band can still show just past the far terrain's reach, where the sky dome draws its own ground above the atmosphere's horizon. The water's reflections do not show the clouds yet, and the clouds' coverage follows the weather where the camera is, not the weather under each cloud.

## Looking at it

One run takes every view (about 4 seconds each after the game starts), into `Saved\Screenshots\Captures\sky\sky_<shot>.png`:

```powershell
powershell -File Tools\playtest_capture.ps1 -Name sky -Settle 8 -Shots ("noon 12:00 64,256,64,90,10;" +
    "sunset 19:58 64,256,64,180,5;" +
    "newmoon clock 64,256,64,90,8 /time moon new;" +
    "firstquarter clock 64,256,64,90,12 /time moon first;" +
    "fullmoon clock 64,256,64,90,12 /time moon full")
```

- `noon` and `sunset` hold the hour on this machine only; the moon shots move the server's clock forward (`/time moon`) and follow it (`clock`).
- `newmoon` is the darkest night: tree sides and far land should read as dark shapes, not black cutouts.
- Every `/time moon` shot waits for midnight, when the moon stands highest in the south, so all three face south. `-Commands "voxel.Sky.Draw 0"` takes the same shot with only Unreal's sky, to compare.

For the light on the land (golden hour, dawn, shadows, the debug views) use the look capture in `docs/lighting.md`.

# Weather

How weather works and how to add to it. A new kind of weather, precipitation or effect is a new file in `definitions/`; only a new effect *kind* (how something moves and draws, such as a tornado) needs code. Run the commands from the repository root.

## How it works

- **Every place has a lasting character.** Its wind is the world's base wind times its biome's `weather.wind`, times a wind map (noise regions a few kilometers wide), plus some for height. Its precipitation value (0 to 100, about the share of time it rains or snows there) is the world's base times the biome's `weather.precipitation`, times a precipitation map. So one desert is windy and the next calm, and one forest rarely sees rain while another often does. A biome with `"precipitation": 0` (desert) never gets rain or snow on its own.
- **Temperature is the climate's**, from 0 (coldest) to 1 (hottest) and colder higher up: the same value a `temperature` range in `when` tests. Screens show it in degrees Celsius, 50 °C per whole unit (`UVoxelWeatherSubsystem::ToCelsius`): 0 reads -15 °C, 0.3 (about where snow starts) 0 °C, 0.6 15 °C and 1 35 °C.
- **Humidity is the climate's too**, from 0 (dry) to 1 (wet), lasting like temperature (deserts low, jungles high): the value a `humidity` range in `when` tests. Screens show it as a percentage, 100 % per whole unit (`UVoxelWeatherSubsystem::ToPercent`): 0.42 reads 42%. It is how wet the climate is, not the air's relative humidity, and rain does not raise it.
- **Screens show the wind at the camera** as it blows now, in km/h (the place's wind in its current spell, times the weather's `wind`, plus the operator's `/wind`; the length of the sample's wind), rounded to whole km/h, with the world's `wind_icon` turned to point where the wind blows, north up like the minimap.
- **Storms drift.** A storm field (3D noise of position and time) drifts with the world's prevailing wind and slowly changes shape. Where a storm passes over a place wet enough for it, rain or snow starts. `storm` in conditions says how deep inside a storm a place is: -2 far from any, 0 where precipitation starts, 1 in the core.
- **Weather types layer.** A world lists its weather types from the base weather up. Each later type covers the earlier ones as far as its `when` conditions hold, fading in over a small margin inside each range, so weather grows and fades instead of switching.
- **Effects** (lightning, tumbleweeds) happen at places and times picked by rolls from the world's seed, as often as their conditions and weather allow.
- **Everyone sees the same weather.** Weather is a pure function of the world's seed, the position, UTC time and the server's weather rows (`crates/weather`), so the game computes it on every machine and the server sends nothing per frame. The server computes it too when a player types `/weather`. Each game uses its computer's UTC clock, which Windows keeps within about a second of the server's; a computer whose clock is far off sees other weather (a known gap: the game does not yet correct its clock from the server's).
- **Operators change it** with chat commands (operators only; anyone may ask without arguments):
  - `/weather` tells the weather where you stand; `/weather <preset> [minutes]` forces a weather type everywhere, ignoring climate, for some minutes (10 by default); `/weather auto` ends that.
  - `/wind <km/h>` adds that much wind everywhere, on top of each place's own (`/wind 0` removes it); `/wind` alone tells the wind where you stand.
  - `/precipitation <-100 to 100>` makes rain and snow that much more (or less) common everywhere; `/precipitation` alone tells the value where you stand.

## The loop

1. Add or change files in `definitions/precipitation/`, `definitions/weather/` or `definitions/weather_effects/`, list new ones in the world's `weather` section, and adjust biome `weather` factors.
2. Check them: `cargo run -q --manifest-path crates/Cargo.toml -p blocktool -- validate`.
3. Read the numbers: `cargo run -q --release --manifest-path crates/Cargo.toml -p worldview -- --seed <seed>` prints, per biome, its wind (average, p10, p90), its precipitation value, how often it is wet and which weather covers it, and how often places with each precipitation value were wet.
4. Publish, run `spacetime call --server local voxeltech sync_content`, rebuild the game, and look at it: `powershell -File Tools\playtest_capture.ps1 -Name weather_storm -Chat "/weather thunderstorm 30" -Options "-VoxelPlaytestStrike"` forces a preset through chat and catches a lightning bolt. Forced weather stays on the server until `/weather auto`.

## Precipitation (`definitions/precipitation/`)

```json
{ "id": "voxeltech:rain", "name": "Rain", "color": "#aebfd0", "opacity": 0.32, "size": [0.025, 0.75],
  "fall_speed": 11, "wind_follow": 0.3, "density": 300, "wets": true }
```

| Field | Meaning |
| --- | --- |
| `color`, `opacity` | Particle color as `#rrggbb`, and how solid one particle looks (0 to 1). |
| `size` | `[width, length]` of a particle in blocks; the length lies along its motion. Rain is a thin streak, snow a small square, dust a soft blob. |
| `fall_speed` | Blocks per second downward. |
| `flutter` | Optional: how far particles drift from side to side, in blocks (snowflakes). |
| `wind_follow` | Share of the wind's speed the particles move with, from 0 (straight down) to 1 (dust). |
| `density` | Particles per 1000 cubic blocks at full strength, at most 500 (the game draws up to 16,000 particles per kind). |
| `wets` | Optional: whether it wets the ground (rain does): darker, shinier ground that dries over about two minutes after it stops, and the rain sound. |

## Weather types (`definitions/weather/`)

```json
{ "id": "voxeltech:thunderstorm", "name": "Thunderstorm", "icon": "voxeltech:storm_cloud",
  "when": { "storm": [0.72, 9], "temperature": [0.48, 1], "humidity": [0.42, 1] },
  "clouds": 1, "darkness": 0.8, "fog": 0.3, "fog_color": "#5f6a77", "wind": 1.9, "gusts": 0.8,
  "precipitation": { "kind": "voxeltech:rain", "amount": 1 } }
```

| Field | Meaning |
| --- | --- |
| `when` | Where and when it happens: optional ranges `[low, high]` for `storm`, `wind` (km/h, the place's wind plus the operator's offset), `temperature` and `humidity` (0 to 1), and an optional `biomes` list. The base weather (first in a world's list) has none. |
| `clouds` | Cloud cover from 0 (clear) to 1 (overcast). Up to 0.3 (clear weather) the sky's blocky clouds are few; more fills the cloud layer up to a closed deck at 1 (`docs/sky.md`). |
| `darkness` | How much it darkens the sun and sky, 0 to 1. |
| `fog`, `fog_color` | Fog thickness from 0 to 1 (mist and sandstorms near 1), and its color: what land fades into as the weather's fog thickens. Clear air's haze is not fog: far land fades into the sky's own light there (`docs/sky.md`, Haze). A biome adds its own haze on top (its `weather.fog` and `weather.fog_color`, `docs/biomes.md`): the thicknesses add up, and each color counts by its share of the thickness, so a desert's dust tints clear air while a storm's own fog wins in a storm. |
| `wind`, `gusts` | Factor on the place's wind speed, and how gusty it is (0 to 1). |
| `precipitation` | Optional: a precipitation ID and how heavily it falls (0 to 1). In natural weather, rain and snow fall harder deeper inside a storm and in wetter places. |
| `icon` | Optional: the icon screens show for it (`definitions/icons/`, see `docs/entities.md`), such as `voxeltech:sun` for clear weather. |

## Weather effects (`definitions/weather_effects/`)

```json
{ "id": "voxeltech:tumbleweed", "name": "Tumbleweed",
  "when": { "storm": [-9, -0.1], "wind": [28, 500], "temperature": [0.55, 1], "humidity": [0, 0.4],
            "biomes": ["voxeltech:desert", "voxeltech:badlands", "voxeltech:savanna"] },
  "per_minute": 90, "reach": 96,
  "kind": { "roll": { "model": "voxeltech:tumbleweed", "lifetime": 30, "size": [0.7, 1.3] } } }
```

| Field | Meaning |
| --- | --- |
| `when` | Conditions, as for weather types. |
| `during` | Optional weather type IDs it needs (lightning needs thunderstorms); it happens as often as they are present. |
| `per_minute` | How many per square kilometer per minute where every condition fully holds. |
| `reach` | How far from the player it can happen, in blocks. |
| `kind` | How it moves and draws: `{"lightning": {"color": "#rrggbb"}}`, a bolt with a flash and thunder; or `{"roll": {"model", "lifetime", "size"}}`, a plant block's model rolling with the wind (make the model a `plant` block, centered in its cube). |

A new kind (a tornado, a meteor shower) is two pieces: a variant of `EffectKind` in `crates/content/src/weather/effect.rs` (its settings and their checks), and a game class implementing `IVoxelWeatherEffect` that reads those settings, registered under the kind's name in `UVoxelWeatherSubsystem::FinishStart`. The weather library and the bridge pass any kind's name and settings (as JSON) through unchanged. A kind with no game class is reported once in the log and not drawn.

## A world's weather (`weather` in `definitions/worlds/*.json`)

| Field | Meaning |
| --- | --- |
| `types` | Weather type IDs from the base weather up. |
| `effects` | Weather effect IDs. |
| `wind` | `base` (km/h), `map_size` (blocks), `map_range` (`[calmest, windiest]` factor), `per_block_up` (extra share per block above sea level), `spell_hours` (how long calm and windy spells last). |
| `precipitation` | `base` (0 to 100), `map_size`, `map_range`. |
| `storms` | `size` (blocks), `speed` (blocks per second, along the prevailing wind), `change_minutes`. |
| `temperature_icon` | The icon screens show beside the temperature (`definitions/icons/`), such as `voxeltech:thermometer`. |
| `humidity_icon` | The icon beside the humidity, such as `voxeltech:humidity` (a drop half full). |
| `wind_icon` | The icon beside the wind's speed, drawn pointing up (north): screens turn it to where the wind blows. Such as `voxeltech:wind_arrow`. |

A world without `weather` keeps a clear, still sky. Biomes take `"weather": {"wind": 1.45, "precipitation": 0.85}` (both 1 when left out).

## In the game

- `UVoxelWeatherSubsystem` (`Source/VoxelTech/*/Weather/`) builds the weather from the server's definitions and seed (again, without a restart, when the `world` row's seed changes), reads `forced_weather` and `weather_offset`, and eases the weather at the camera toward its latest sample (`voxel.Weather.Fade`, 6 s by default).
- The weather tells the sky (`UVoxelSkySubsystem`, `docs/sky.md`) how dark it is and when lightning flashes; the sky dims the sun, the moon and the open sky's light by `darkness`, lowering the exposure and dulling colors so auto-exposure does not brighten storms back up.
- It also tells the sky its `clouds`, the world's seed and the temperature where the camera is (`FVoxelSkyWeather`). The sky draws the clouds as blocks (`docs/sky.md`, What the sky draws), in all weather: `clouds` sets how many cells of the cloud layer hold a cloud, `voxel.Sky.ClearClouds` (0.15) of them in clear weather (`clouds` 0.3), growing to a closed deck at 1; `darkness` darkens their undersides and thickens them in a storm. The aurora shows only below the temperature 0.3 (0 C), and storms hide it. Coverage follows the weather where the camera is, not the weather under each cloud (a known gap). The clouds also shade the ground (`docs/lighting.md`).
- `AVoxelWeatherActor` follows the camera: fog (`UVoxelFogAndCloudsComponent`: height fog, laid on the sea so mist gathers in low ground, for `fog`; the clouds are the sky's, see below, and the component only hides the level's volumetric clouds), one precipitation layer per kind (`M_VoxelPrecipitation`, hidden under roofs, leaves and water), wet ground (the `M_VoxelWetness` decal over the weather map's wetness), and generated rain and thunder sound (no wind sound: its low roar sounded like surf in calm weather).
- The height fog is the weather's own: the level's thickness times 40 times `fog` squared, so clear air (`fog` 0.02) has almost none, overcast a little, and rain, snow, mist and dust more and more. In light weather it starts 40% of the way to the far terrain's reach (`voxel.Weather.ClearFogShare`, 0.4; 0 starts it at the camera); the start comes in as the weather's `fog` thickens and sits at the camera from `fog` 0.4 up (snow, storms, mist, sandstorms), and under rock it is the cave fog's start (`UVoxelFogAndCloudsComponent::FogStart`).
- The height fog glows in the weather's `fog_color` lit by the sky's daylight color (`UVoxelSkySubsystem::GetDaylightColor`: red at sunset, dim at night) and dimmed by `darkness`, with the sky atmosphere's blue on top. It stops just past the far terrain's reach (1.05 times it), so the sky beyond keeps its own color. Clear air's haze is the sky's (`FVoxelSkyHaze`, `docs/sky.md`, Haze): the fog component works out its reach and hands it to the sky with the weather (`FVoxelSkyWeather::Haze`). It used to be a second, even fog layer tinted like the fog, the fog barrier, but its near-white wall hid every hill past about 3 km and stood out against the bluer sky; the haze leaves 3% at the reach just as the barrier did, so where far terrain stops still never shows. Under rock (`UVoxelSkySubsystem::GetUnderRock`, `docs/sky.md`) the primary layer becomes a cave fog, as in vanilla Minecraft: black, as thick at every height (no longer thicker toward the sea), starting 120 m away and hiding everything past about 350 m, so nothing past the near land shows down a long cave.
- Toward the sun the haze glows in the sun's color through the air (the fog's directional inscattering): `voxel.Weather.SunHaze` (2) is how brightly, `voxel.Weather.SunHazeTightness` (8) how tightly it gathers around the sun. It is dimmed in storms and gone under rock, and it is warm around a low sun, so far trees and hills fade into its light.
- There is no volumetric fog. It scatters light by Unreal's shadow maps, which the voxel lighting does without (`docs/lighting.md`), so it would glow in caves.
- Plants and leaves sway with `add_wind` (`Tools/assets/setup_weather_assets.py`), which reads the wind's direction and phase from `MPC_Weather` and each place's wind strength from `RT_WeatherMap`, so a windy plain sways harder than the forest beside it.
- Lightning (`AVoxelLightningBolt`) comes from its event's seed, so every player sees the same strike: a jagged channel with forks (`VoxelLightningShape`), a dim leader growing down from the cloud, then one to four return strokes that light the ground and flash the sky (forks light only on the first), and a fading glow. `voxel.Weather.Strike` strikes lightning 300 m in front of the camera (`voxel.Weather.Strike 2000` strikes 2 km away).

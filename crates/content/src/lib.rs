//! Game content: the JSON definition files under `definitions/`, checked
//! when loaded and registered by ID. Blocks bake into 31-cube voxel models on
//! demand. The server module, the world generator and blocktool all read
//! content through this crate, so they always agree.

mod animations;
mod blocks;
mod content_error;
mod content_id;
mod effects;
mod entities;
mod fluids;
mod icons;
mod items;
mod model;
mod noise;
mod recipes;
mod stable_hash;
mod tags;
mod weather;
mod world;

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

pub use animations::{ACTIONS, Animation, Inputs, PartMotion};
pub use blocks::{BlockEffects, BlockId, BlockLight, BlockRotation, BlockType, Facing, Footprint, Glow, Hardness, IconAnimation, Surface, SurfacePreset, Surfaces, Variant, VariantId};
pub use content_error::ContentError;
pub use content_id::ContentId;
pub use effects::{Effect, Emitter, EmitterColors, EmitterResponse, Spawn, Trigger};
pub use fluids::{FLOWING_AMOUNTS, Fluid, FluidAppearance, FluidInteractions, FluidReaction, FluidState};
pub use entities::{
    Appearance, Attack, BlockSet, Body, Category, EntityType, Equipment, FlyAround, Goal, Graze, Hops, Idle, Life, Look, LookAround,
    Movement, Near, Painted, Part, Perch, Sit, SpawnRule, SpawnTime, Stat, Temperament, Walk, Wander, Wearable,
};
pub use icons::{Icon, LARGEST_ICON};
pub use items::{BLOCK_STACK, HeldFluid, ItemType, LARGEST_STACK};
pub use stable_hash::stable_hash;
pub use tags::{Tag, TagKind, Tags};
pub use model::{DETAIL_PATTERN_BLOCKS, DETAIL_VOXELS, Details, DetailsDefinition, ModelDefinition, Rgb, VOXELS_PER_SIDE, VoxelModel};
pub use recipes::{GRID_CELLS, GRID_SIDE, GridItems, GridPattern, Ingredient, IngredientCount, ItemCount, MOST_CRAFTS, Recipe, RecipeShape, Station, crafts_allowed};
pub use weather::{
    BiomeWeather, Conditions, EffectKind, Lightning, MOST_PRECIPITATION_KINDS, Precipitation, PrecipitationSettings, Roll, Storms, WeatherEffect,
    WeatherFall, WeatherType, WindSettings, WorldWeather,
};
pub use world::{
    Biome, BiomePlace, Relief, BoulderShape, BushShape, CanyonShape, Caves, Climate, CoverPlace, Crown, FallenLogShape, Feature, FeatureLayer, GroundCover,
    ATOLL_REEF, AtollShape, DuneShape, FjordShape, Landform, LandformClimate, LandformShape, RegionPlace, SeaCliffShape, SinkholeShape, Moon, Outcrops, Physics, PoolShape, Ravines, Realistic, Region, SECTION_BLOCKS, Shape, SpireFieldShape,
    SpireShape, Strata, SurfacePatch, TerraceShape, Terrain, TreeShape, Vein, VeinPlacement, VolcanoLava, VolcanoShape, WorldSky, WorldType,
};

/// The definition folders, in load order: each kind can refer to the kinds before it.
const FOLDERS: [&str; 21] = [
    "icons",
    "effects",
    "surfaces",
    "fluids",
    "blocks",
    "fluid_reactions",
    "veins",
    "features",
    "landforms",
    "biomes",
    "precipitation",
    "weather",
    "weather_effects",
    "worlds",
    "animations",
    "entities",
    "wearables",
    "items",
    "item_tags",
    "block_tags",
    "recipes",
];

/// Every registered definition, keyed by ID.
pub struct Content {
    icons: BTreeMap<ContentId, Icon>,
    effects: BTreeMap<ContentId, Effect>,
    surfaces: BTreeMap<ContentId, SurfacePreset>,
    blocks: BTreeMap<BlockId, BlockType>,
    fluid_reactions: BTreeMap<ContentId, FluidReaction>,
    veins: BTreeMap<ContentId, Vein>,
    features: BTreeMap<ContentId, Feature>,
    landforms: BTreeMap<ContentId, Landform>,
    biomes: BTreeMap<ContentId, Biome>,
    precipitation: BTreeMap<ContentId, Precipitation>,
    weather_types: BTreeMap<ContentId, WeatherType>,
    weather_effects: BTreeMap<ContentId, WeatherEffect>,
    world_types: BTreeMap<ContentId, WorldType>,
    animations: BTreeMap<ContentId, animations::AnimationDefinition>,
    entities: BTreeMap<ContentId, EntityType>,
    wearables: BTreeMap<ContentId, Wearable>,
    items: BTreeMap<String, ItemType>,
    recipes: BTreeMap<ContentId, Recipe>,
    tags: Tags,
}

impl Content {
    /// Block types in ID order.
    pub fn blocks(&self) -> impl Iterator<Item = &BlockType> {
        self.blocks.values()
    }

    /// Every item tag and block tag.
    pub fn tags(&self) -> &Tags {
        &self.tags
    }

    pub fn block(&self, id: &str) -> Option<&BlockType> {
        self.blocks.get(id)
    }

    /// The blocks of fluids (water, lava), in ID order.
    pub fn fluids(&self) -> impl Iterator<Item = &BlockType> {
        self.blocks().filter(|block| block.liquid())
    }

    /// What happens where two fluids meet, in ID order.
    pub fn fluid_reactions(&self) -> impl Iterator<Item = &FluidReaction> {
        self.fluid_reactions.values()
    }

    /// The block type a variant belongs to, such as `log` for `voxeltech:log/birch`.
    pub fn block_of(&self, variant: &str) -> Option<&BlockType> {
        self.blocks().find(|block| block.variants.iter().any(|candidate| candidate.id.as_str() == variant))
    }

    /// Every placeable variant of every block type, in ID order.
    pub fn variants(&self) -> impl Iterator<Item = &Variant> {
        self.blocks().flat_map(|block| &block.variants)
    }

    pub fn variant(&self, id: &str) -> Option<&Variant> {
        self.variants().find(|variant| variant.id.as_str() == id)
    }

    pub fn veins(&self) -> impl Iterator<Item = &Vein> {
        self.veins.values()
    }

    pub fn features(&self) -> impl Iterator<Item = &Feature> {
        self.features.values()
    }

    pub fn biomes(&self) -> impl Iterator<Item = &Biome> {
        self.biomes.values()
    }

    pub fn world_types(&self) -> impl Iterator<Item = &WorldType> {
        self.world_types.values()
    }

    pub fn vein(&self, id: &str) -> Option<&Vein> {
        self.veins.get(id)
    }

    pub fn feature(&self, id: &str) -> Option<&Feature> {
        self.features.get(id)
    }

    pub fn landforms(&self) -> impl Iterator<Item = &Landform> {
        self.landforms.values()
    }

    pub fn landform(&self, id: &str) -> Option<&Landform> {
        self.landforms.get(id)
    }

    pub fn biome(&self, id: &str) -> Option<&Biome> {
        self.biomes.get(id)
    }

    pub fn world_type(&self, id: &str) -> Option<&WorldType> {
        self.world_types.get(id)
    }

    pub fn precipitations(&self) -> impl Iterator<Item = &Precipitation> {
        self.precipitation.values()
    }

    pub fn weather_types(&self) -> impl Iterator<Item = &WeatherType> {
        self.weather_types.values()
    }

    pub fn weather_effects(&self) -> impl Iterator<Item = &WeatherEffect> {
        self.weather_effects.values()
    }

    pub fn precipitation(&self, id: &str) -> Option<&Precipitation> {
        self.precipitation.get(id)
    }

    pub fn weather_type(&self, id: &str) -> Option<&WeatherType> {
        self.weather_types.get(id)
    }

    pub fn effects(&self) -> impl Iterator<Item = &Effect> {
        self.effects.values()
    }

    pub fn effect(&self, id: &str) -> Option<&Effect> {
        self.effects.get(id)
    }

    /// Surface presets (`definitions/surfaces/`) in ID order.
    pub fn surface_presets(&self) -> impl Iterator<Item = &SurfacePreset> {
        self.surfaces.values()
    }

    pub fn weather_effect(&self, id: &str) -> Option<&WeatherEffect> {
        self.weather_effects.get(id)
    }

    /// The world type players start in. Loading fails unless exactly one is marked `home`.
    pub fn home_world_type(&self) -> &WorldType {
        self.world_types().find(|world| world.home).expect("checked at load")
    }

    /// How many animation files there are; each creature carries its own copy of the one it names.
    pub fn animation_count(&self) -> usize {
        self.animations.len()
    }

    pub(crate) fn animation(&self, id: &str) -> Option<&animations::AnimationDefinition> {
        self.animations.get(id)
    }

    /// Entity types (creatures, the player) in ID order.
    pub fn entities(&self) -> impl Iterator<Item = &EntityType> {
        self.entities.values()
    }

    pub fn entity(&self, id: &str) -> Option<&EntityType> {
        self.entities.get(id)
    }

    /// The entity type players are. Loading fails unless exactly one is marked `player`.
    pub fn player_entity(&self) -> &EntityType {
        self.entities().find(|entity| entity.player).expect("checked at load")
    }

    pub fn wearables(&self) -> impl Iterator<Item = &Wearable> {
        self.wearables.values()
    }

    pub fn wearable(&self, id: &str) -> Option<&Wearable> {
        self.wearables.get(id)
    }

    /// Checks that a look (such as one a player picked) fits the entity.
    pub fn check_look(&self, entity: &EntityType, look: &Look) -> Result<(), String> {
        entities::check_look(entity, look, self)
    }

    /// Every part of the entity, in part order, wearing a look that passed `check_look`.
    pub fn bake_look(&self, entity: &EntityType, look: &Look) -> Vec<VoxelModel> {
        entities::paint_look(entity, look, self, None).parts
    }

    /// The creature numbered `seed` wearing a look that passed `check_look`: its
    /// parts with its own varying colors (as written for `None`), and which glow.
    pub fn paint_creature(&self, entity: &EntityType, look: &Look, seed: Option<u32>) -> Painted {
        entities::paint_look(entity, look, self, seed)
    }

    /// Whether a look's colors differ from one creature to the next.
    pub fn look_varies(&self, entity: &EntityType, look: &Look) -> bool {
        entities::worn(entity, look, self).any(|wearable| wearable.varies())
    }

    /// The default appearance plus the wearables of the starting items: how a
    /// new creature of this type looks.
    pub fn starting_look(&self, entity: &EntityType) -> Look {
        let mut look = entity.appearance.default.clone();
        for item in &entity.equipment.starting {
            let wearable = self.worn_wearable(item.as_str()).expect("starting items checked at load");
            look.insert(wearable.slot.clone(), wearable.id.clone());
        }
        look
    }

    /// Item types in ID order: files in `definitions/items/` and every placeable block variant.
    pub fn items(&self) -> impl Iterator<Item = &ItemType> {
        self.items.values()
    }

    pub fn item(&self, id: &str) -> Option<&ItemType> {
        self.items.get(id)
    }

    /// The item `empty` (a bucket) becomes once filled with `fluid`, when there is one.
    pub fn filled_with(&self, empty: &str, fluid: &str) -> Option<&ItemType> {
        self.items().find(|item| item.fluid.as_ref().is_some_and(|held| held.empty == empty && held.fluid.as_str() == fluid))
    }

    /// Whether an item is an empty container some fluid fills (a bucket).
    pub fn holds_fluids(&self, item: &str) -> bool {
        self.items().any(|full| full.fluid.as_ref().is_some_and(|held| held.empty == item))
    }

    /// The wearable an item shows when worn, if it is worn at all.
    pub fn worn_wearable(&self, item: &str) -> Option<&Wearable> {
        let wear = self.item(item)?.wear.as_ref()?;
        self.wearable(wear.as_str())
    }

    /// Icons in ID order.
    pub fn icons(&self) -> impl Iterator<Item = &Icon> {
        self.icons.values()
    }

    pub fn icon(&self, id: &str) -> Option<&Icon> {
        self.icons.get(id)
    }

    /// Recipes in ID order.
    pub fn recipes(&self) -> impl Iterator<Item = &Recipe> {
        self.recipes.values()
    }

    pub fn recipe(&self, id: &str) -> Option<&Recipe> {
        self.recipes.get(id)
    }

    /// The recipe the crafting grid makes, the first in ID order when several do.
    pub fn match_grid(&self, grid: &GridItems) -> Option<&Recipe> {
        self.recipes().find(|recipe| recipe.shape.matches(grid))
    }
}

/// Loads every definition file under `dir` (the repository's `definitions/` folder).
pub fn load_content(dir: &Path) -> Result<Content, ContentError> {
    let mut files = Vec::new();
    for path in definition_files(dir)? {
        let text = std::fs::read_to_string(&path).map_err(|err| ContentError::new(path.display(), err))?;
        files.push((path.display().to_string(), text));
    }
    parse_content(files)
}

/// Every `*.json` file under the definition folders in `dir`, in load order.
pub fn definition_files(dir: &Path) -> Result<Vec<PathBuf>, ContentError> {
    let mut files = Vec::new();
    for folder in FOLDERS {
        let folder_dir = dir.join(folder);
        if !folder_dir.exists() {
            continue;
        }
        let mut paths = Vec::new();
        collect_definition_files(&folder_dir, &mut paths)?;
        paths.sort_by(|left, right| left.file_name().cmp(&right.file_name()).then_with(|| left.cmp(right)));
        files.extend(paths);
    }
    Ok(files)
}

fn collect_definition_files(dir: &Path, files: &mut Vec<PathBuf>) -> Result<(), ContentError> {
    let entries = std::fs::read_dir(dir).map_err(|err| ContentError::new(dir.display(), err))?;
    for entry in entries {
        let entry = entry.map_err(|err| ContentError::new(dir.display(), err))?;
        let path = entry.path();
        let kind = entry.file_type().map_err(|err| ContentError::new(path.display(), err))?;
        if kind.is_dir() {
            collect_definition_files(&path, files)?;
        } else if kind.is_file() && path.extension().is_some_and(|ext| ext == "json") {
            files.push(path);
        }
    }
    Ok(())
}

/// Parses definition files given as `(path, JSON text)`, for callers that
/// embed the files instead of reading a folder (the server module). The
/// category in the path (`blocks/rocks/stone.json`) says what kind of definition it is.
pub fn parse_content(files: impl IntoIterator<Item = (String, String)>) -> Result<Content, ContentError> {
    let mut by_folder: BTreeMap<&str, Vec<(String, String)>> = BTreeMap::new();
    for (label, text) in files {
        // Some Windows editors start files with a byte order mark, which JSON does not allow.
        let text = text.strip_prefix('\u{feff}').map(str::to_string).unwrap_or(text);
        let folder = folder_of(&label).ok_or_else(|| {
            ContentError::new(&label, format!("definition files go in one of these folders: {}", FOLDERS.join(", ")))
        })?;
        by_folder.entry(folder).or_default().push((label, text));
    }
    let mut take = |folder: &str| by_folder.remove(folder).unwrap_or_default();
    let mut icons = BTreeMap::new();
    for (label, text) in take("icons") {
        let icon = icons::parse_icon(&text).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut icons, icon.id.clone(), icon, &label)?;
    }
    let effects = effects::load_effects(take("effects"))?;
    let mut surfaces = BTreeMap::new();
    for (label, text) in take("surfaces") {
        let preset = blocks::parse_preset(&text).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut surfaces, preset.id.clone(), preset, &label)?;
    }
    let mut content = Content {
        icons,
        blocks: blocks::assemble(take("blocks"), take("fluids"), &effects, &surfaces)?,
        fluid_reactions: BTreeMap::new(),
        effects,
        surfaces,
        veins: BTreeMap::new(),
        features: BTreeMap::new(),
        landforms: BTreeMap::new(),
        biomes: BTreeMap::new(),
        precipitation: BTreeMap::new(),
        weather_types: BTreeMap::new(),
        weather_effects: BTreeMap::new(),
        world_types: BTreeMap::new(),
        animations: BTreeMap::new(),
        entities: BTreeMap::new(),
        wearables: BTreeMap::new(),
        items: BTreeMap::new(),
        recipes: BTreeMap::new(),
        tags: Tags::default(),
    };
    for (label, text) in take("fluid_reactions") {
        let reaction = fluids::parse_reaction(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.fluid_reactions, reaction.id.clone(), reaction, &label)?;
    }
    for (label, text) in take("veins") {
        let vein = world::parse_vein(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.veins, vein.id.clone(), vein, &label)?;
    }
    for (label, text) in take("features") {
        let feature = world::parse_feature(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.features, feature.id.clone(), feature, &label)?;
    }
    for (label, text) in take("landforms") {
        let landform = world::parse_landform(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.landforms, landform.id.clone(), landform, &label)?;
    }
    for (label, text) in take("biomes") {
        let biome = world::parse_biome(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.biomes, biome.id.clone(), biome, &label)?;
    }
    for (label, text) in take("precipitation") {
        let fall = weather::parse_precipitation(&text).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.precipitation, fall.id.clone(), fall, &label)?;
    }
    for (label, text) in take("weather") {
        let weather = weather::parse_weather_type(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.weather_types, weather.id.clone(), weather, &label)?;
    }
    for (label, text) in take("weather_effects") {
        let effect = weather::parse_weather_effect(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.weather_effects, effect.id.clone(), effect, &label)?;
    }
    for (label, text) in take("worlds") {
        let world = world::parse_world_type(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.world_types, world.id.clone(), world, &label)?;
    }
    let homes = content.world_types().filter(|world| world.home).count();
    if homes != 1 {
        return Err(ContentError::new("worlds", format!("exactly one world type must have \"home\": true, found {homes}")));
    }
    for (label, text) in take("animations") {
        let animation = animations::parse_animation(&text).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.animations, animation.id.clone(), animation, &label)?;
    }
    let mut entity_files = Vec::new();
    for (label, text) in take("entities") {
        let entity = entities::parse_entity(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        entity_files.push((label.clone(), entity.id.clone()));
        insert_unique(&mut content.entities, entity.id.clone(), entity, &label)?;
    }
    for (label, text) in take("wearables") {
        let wearable = entities::parse_wearable(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.wearables, wearable.id.clone(), wearable, &label)?;
    }
    for (label, text) in take("items") {
        let item = items::parse_item(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        if content.items.contains_key(&item.id) {
            return Err(ContentError::new(&label, format!("ID '{}' is already used by another item", item.id)));
        }
        content.items.insert(item.id.clone(), item);
    }
    for variant in content.variants() {
        if content.items.contains_key(variant.id.as_str()) {
            return Err(ContentError::new("items", format!("an item file uses ID '{}', which is already the item of that block", variant.id)));
        }
    }
    // A fluid's source is an item like any block's; its flowing and falling cells are not.
    let placeable = content.variants().filter(|variant| variant.fluid.is_none_or(|state| state == FluidState::Source));
    let block_items: Vec<ItemType> = placeable.map(items::block_item).collect();
    for item in block_items {
        content.items.insert(item.id.clone(), item);
    }
    items::check_fluid_containers(&content)?;
    // Tags name items (block items included) and blocks; recipes name items and tags.
    content.tags = tags::build_tags(take("item_tags"), take("block_tags"), &content)?;
    // A block's `placement.stands_on` names blocks and block tags, worked out only now.
    let placed: Vec<BlockId> = content.blocks.iter().filter(|(_, block)| block.placement.is_some()).map(|(id, _)| id.clone()).collect();
    for id in placed {
        let mut placement = content.blocks.get_mut(&id).and_then(|block| block.placement.take()).expect("listed above");
        placement.resolve(&content).map_err(|message| ContentError::new(format!("blocks ({id})"), message))?;
        content.blocks.get_mut(&id).expect("listed above").placement = Some(placement);
    }
    for (label, text) in take("recipes") {
        let recipe = recipes::parse_recipe(&text, &content).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut content.recipes, recipe.id.clone(), recipe, &label)?;
    }
    recipes::check_hidden_recipes(&content).map_err(|message| ContentError::new("recipes", message))?;
    let players = content.entities().filter(|entity| entity.player).count();
    if players != 1 {
        return Err(ContentError::new("entities", format!("exactly one entity type must have \"player\": true, found {players}")));
    }
    // An entity names wearables and items, which load after it.
    for (label, id) in &entity_files {
        let entity = &content.entities[id];
        entities::check_entity_defaults(entity, &content).map_err(|message| ContentError::new(label, message))?;
        // Every creature can be placed from the creative item list.
        if !entity.player && !content.items.values().any(|item| item.spawns.as_ref().is_some_and(|spawns| spawns.as_str() == id.as_str())) {
            return Err(ContentError::new(label, format!("no item spawns '{id}': add its spawn egg (docs/entities.md)")));
        }
    }
    // A creature's life names blocks and block tags, which load before it but are only worked out here.
    for (label, id) in &entity_files {
        let Some(mut life) = content.entities.get_mut(id).and_then(|entity| entity.life.take()) else { continue };
        entities::resolve_life(&mut life, &content).map_err(|message| ContentError::new(label, message))?;
        content.entities.get_mut(id).expect("loaded above").life = Some(life);
    }
    Ok(content)
}

/// The definition category of a file: the outermost category folder in its path (`blocks/rocks/stone.json` is a
/// block), so folders below it only sort files and may take any name (a tag file in `block_tags/c/items/`).
fn folder_of(label: &str) -> Option<&'static str> {
    let folders: Vec<&str> = label.split(['/', '\\']).collect();
    folders[..folders.len().saturating_sub(1)].iter().find_map(|part| FOLDERS.into_iter().find(|folder| folder == part))
}

fn insert_unique<T>(map: &mut BTreeMap<ContentId, T>, id: ContentId, value: T, label: &str) -> Result<(), ContentError> {
    if map.contains_key(&id) {
        return Err(ContentError::new(label, format!("ID '{id}' is already used by another file in the same folder")));
    }
    map.insert(id, value);
    Ok(())
}

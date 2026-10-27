//! Loading the definitions: the files sorted by folder, each folder parsed in
//! load order into its registry, then what a kind names that loads after it
//! checked once everything is in. `parse_content` is the entry.

use std::collections::BTreeMap;

use crate::recipes::RecipeOfFile;
use crate::{
    Content, ContentError, ContentId, Effect, EntityType, FOLDERS, FluidState, Icon, ItemType, SurfacePreset, Tags, animations, blocks, effects,
    entities, fluids, folder_of, icons, insert_unique, items, machines, materials, recipes, tags, weather, world, BlockId,
};

/// The files of each definition folder, as (path, JSON text).
type Folders = BTreeMap<&'static str, Vec<(String, String)>>;

/// What every block is drawn and lit with: icons, effects and surface presets.
type Looks = (BTreeMap<ContentId, Icon>, BTreeMap<ContentId, Effect>, BTreeMap<ContentId, SurfacePreset>);

/// Parses definition files given as `(path, JSON text)`, for callers that
/// embed the files instead of reading a folder (the server module). The
/// category in the path (`blocks/rocks/stone.json`) says what kind of definition it is.
pub fn parse_content(files: impl IntoIterator<Item = (String, String)>) -> Result<Content, ContentError> {
    let mut folders = sort_by_folder(files)?;
    let mut content = load_blocks(&mut folders)?;
    load_world(&mut content, &mut folders)?;
    let entity_files = load_living(&mut content, &mut folders)?;
    load_items_and_recipes(&mut content, &mut folders)?;
    finish(content, &entity_files)
}

fn sort_by_folder(files: impl IntoIterator<Item = (String, String)>) -> Result<Folders, ContentError> {
    let mut by_folder = Folders::new();
    for (label, text) in files {
        // Some Windows editors start files with a byte order mark, which JSON does not allow.
        let text = text.strip_prefix('\u{feff}').map(str::to_string).unwrap_or(text);
        let folder = folder_of(&label).ok_or_else(|| {
            ContentError::new(&label, format!("definition files go in one of these folders: {}", FOLDERS.join(", ")))
        })?;
        by_folder.entry(folder).or_default().push((label, text));
    }
    Ok(by_folder)
}

fn take(folders: &mut Folders, folder: &str) -> Vec<(String, String)> {
    folders.remove(folder).unwrap_or_default()
}

/// Parses each file of a folder and registers it by its ID, refusing an ID used twice in the folder.
fn load_folder<T>(
    files: Vec<(String, String)>,
    parse: impl Fn(&str) -> Result<T, String>,
    id: impl Fn(&T) -> ContentId,
) -> Result<BTreeMap<ContentId, T>, ContentError> {
    let mut registry = BTreeMap::new();
    for (label, text) in files {
        let value = parse(&text).map_err(|message| ContentError::new(&label, message))?;
        insert_unique(&mut registry, id(&value), value, &label)?;
    }
    Ok(registry)
}

/// The blocks and what they are made of: looks, forms, machines and materials (whose ores add block variants).
fn load_blocks(folders: &mut Folders) -> Result<Content, ContentError> {
    let (icons, effects, surfaces) = load_looks(folders)?;
    let forms = load_folder(take(folders, "forms"), materials::parse_form, |form| form.id.clone())?;
    let machines = load_folder(take(folders, "machines"), machines::parse_machine, |machine| machine.id.clone())?;
    let (materials, ores) = materials::load_materials(take(folders, "materials"), &forms)?;
    let blocks = blocks::assemble(take(folders, "blocks"), take(folders, "fluids"), ores, &effects, &surfaces)?;
    Ok(Content {
        icons,
        blocks,
        fluid_reactions: BTreeMap::new(),
        effects,
        surfaces,
        forms,
        machines,
        materials,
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
        machine_recipes: BTreeMap::new(),
        tags: Tags::default(),
    })
}

fn load_looks(folders: &mut Folders) -> Result<Looks, ContentError> {
    let icons = load_folder(take(folders, "icons"), icons::parse_icon, |icon| icon.id.clone())?;
    let effects = effects::load_effects(take(folders, "effects"))?;
    let surfaces = load_folder(take(folders, "surfaces"), blocks::parse_preset, |preset| preset.id.clone())?;
    Ok((icons, effects, surfaces))
}

/// The land and the sky: what fluids do where they meet, veins, features, landforms, biomes, weather and worlds.
fn load_world(content: &mut Content, folders: &mut Folders) -> Result<(), ContentError> {
    load_terrain(content, folders)?;
    load_climate(content, folders)
}

fn load_terrain(content: &mut Content, folders: &mut Folders) -> Result<(), ContentError> {
    content.fluid_reactions = load_folder(take(folders, "fluid_reactions"), |text| fluids::parse_reaction(text, content), |reaction| reaction.id.clone())?;
    content.veins = load_folder(take(folders, "veins"), |text| world::parse_vein(text, content), |vein| vein.id.clone())?;
    content.features = load_folder(take(folders, "features"), |text| world::parse_feature(text, content), |feature| feature.id.clone())?;
    content.landforms = load_folder(take(folders, "landforms"), |text| world::parse_landform(text, content), |landform| landform.id.clone())?;
    content.biomes = load_folder(take(folders, "biomes"), |text| world::parse_biome(text, content), |biome| biome.id.clone())?;
    Ok(())
}

/// Precipitation, weather types and effects, and world types, exactly one of them the home world.
fn load_climate(content: &mut Content, folders: &mut Folders) -> Result<(), ContentError> {
    content.precipitation = load_folder(take(folders, "precipitation"), weather::parse_precipitation, |fall| fall.id.clone())?;
    content.weather_types = load_folder(take(folders, "weather"), |text| weather::parse_weather_type(text, content), |weather| weather.id.clone())?;
    content.weather_effects =
        load_folder(take(folders, "weather_effects"), |text| weather::parse_weather_effect(text, content), |effect| effect.id.clone())?;
    content.world_types = load_folder(take(folders, "worlds"), |text| world::parse_world_type(text, content), |world| world.id.clone())?;
    let homes = content.world_types().filter(|world| world.home).count();
    if homes != 1 {
        return Err(ContentError::new("worlds", format!("exactly one world type must have \"home\": true, found {homes}")));
    }
    Ok(())
}

/// Animations, creatures and wearables; gives each creature's file and ID, for the checks once items load.
fn load_living(content: &mut Content, folders: &mut Folders) -> Result<Vec<(String, ContentId)>, ContentError> {
    content.animations = load_folder(take(folders, "animations"), animations::parse_animation, |animation| animation.id.clone())?;
    let mut entity_files = Vec::new();
    for (label, text) in take(folders, "entities") {
        let entity = entities::parse_entity(&text, content).map_err(|message| ContentError::new(&label, message))?;
        entity_files.push((label.clone(), entity.id.clone()));
        insert_unique(&mut content.entities, entity.id.clone(), entity, &label)?;
    }
    content.wearables = load_folder(take(folders, "wearables"), |text| entities::parse_wearable(text, content), |wearable| wearable.id.clone())?;
    Ok(entity_files)
}

/// Items, then the tags naming them, block placements naming tags, and recipes naming items and tags.
fn load_items_and_recipes(content: &mut Content, folders: &mut Folders) -> Result<(), ContentError> {
    load_items(content, take(folders, "items"))?;
    content.tags = tags::build_tags(take(folders, "item_tags"), take(folders, "block_tags"), materials::form_tags(content), content)?;
    resolve_placements(content)?;
    load_recipes(content, take(folders, "recipes"))
}

/// Items come from item files, block variants and materials' forms; each ID from one of them only.
fn load_items(content: &mut Content, files: Vec<(String, String)>) -> Result<(), ContentError> {
    let mut sources = BTreeMap::new();
    for (label, text) in files {
        let item = items::parse_item(&text, content).map_err(|message| ContentError::new(&label, message))?;
        insert_item(content, &mut sources, item, label)?;
    }
    add_made_items(content, &mut sources)?;
    items::check_fluid_containers(content)
}

/// Every placeable block variant's item, and every material's form items.
fn add_made_items(content: &mut Content, sources: &mut BTreeMap<String, String>) -> Result<(), ContentError> {
    // A fluid's source is an item like any block's; its flowing and falling cells are not.
    let placeable = content.variants().filter(|variant| variant.fluid.is_none_or(|state| state == FluidState::Source));
    let block_items: Vec<(String, ItemType)> = placeable.map(|variant| (format!("blocks ({})", variant.id), items::block_item(variant))).collect();
    for (label, item) in block_items.into_iter().chain(materials::form_items(content)?) {
        insert_item(content, sources, item, label)?;
    }
    Ok(())
}

/// Adds an item, refusing an ID another file already made; `sources` remembers which file made each.
fn insert_item(content: &mut Content, sources: &mut BTreeMap<String, String>, item: ItemType, label: String) -> Result<(), ContentError> {
    if let Some(first) = sources.get(&item.id) {
        return Err(ContentError::new(&label, format!("item ID '{}' is already made by {first}", item.id)));
    }
    sources.insert(item.id.clone(), label);
    content.items.insert(item.id.clone(), item);
    Ok(())
}

/// A block's `placement.stands_on` names blocks and block tags, worked out once tags load.
fn resolve_placements(content: &mut Content) -> Result<(), ContentError> {
    let placed: Vec<BlockId> = content.blocks.iter().filter(|(_, block)| block.placement.is_some()).map(|(id, _)| id.clone()).collect();
    for id in placed {
        let mut placement = content.blocks.get_mut(&id).and_then(|block| block.placement.take()).expect("listed above");
        placement.resolve(content).map_err(|message| ContentError::new(format!("blocks ({id})"), message))?;
        content.blocks.get_mut(&id).expect("listed above").placement = Some(placement);
    }
    Ok(())
}

/// Recipe files, then the recipes materials make; grid and machine recipes share one set of IDs.
fn load_recipes(content: &mut Content, files: Vec<(String, String)>) -> Result<(), ContentError> {
    let mut sources = BTreeMap::new();
    for (label, text) in files {
        let recipe = recipes::parse_recipe(&text, content).map_err(|message| ContentError::new(&label, message))?;
        insert_recipe(content, &mut sources, recipe, label)?;
    }
    add_made_recipes(content, &mut sources)?;
    check_recipes(content)
}

/// Every material's tool recipes and furnace recipes.
fn add_made_recipes(content: &mut Content, sources: &mut BTreeMap<ContentId, String>) -> Result<(), ContentError> {
    let tool_recipes = materials::tool_recipes(content)?.into_iter().map(|(label, recipe)| (label, RecipeOfFile::Grid(recipe)));
    let smelting = materials::smelting_recipes(content)?.into_iter().map(|(label, recipe)| (label, RecipeOfFile::Machine(recipe)));
    for (label, recipe) in tool_recipes.chain(smelting).collect::<Vec<_>>() {
        insert_recipe(content, sources, recipe, label)?;
    }
    Ok(())
}

/// Adds a grid or machine recipe, refusing an ID another file already made; `sources` remembers which file made each.
fn insert_recipe(content: &mut Content, sources: &mut BTreeMap<ContentId, String>, recipe: RecipeOfFile, label: String) -> Result<(), ContentError> {
    let id = match &recipe {
        RecipeOfFile::Grid(recipe) => recipe.id.clone(),
        RecipeOfFile::Machine(recipe) => recipe.id.clone(),
    };
    if let Some(first) = sources.get(&id) {
        return Err(ContentError::new(&label, format!("recipe ID '{id}' is already made by {first}")));
    }
    sources.insert(id.clone(), label);
    match recipe {
        RecipeOfFile::Grid(recipe) => {
            content.recipes.insert(id, recipe);
        }
        RecipeOfFile::Machine(recipe) => {
            content.machine_recipes.insert(id, recipe);
        }
    }
    Ok(())
}

/// Refuses a recipe another hides, and a recipe taking a tool.
fn check_recipes(content: &Content) -> Result<(), ContentError> {
    let in_recipes = |message: String| ContentError::new("recipes", message);
    recipes::check_hidden_recipes(content).map_err(in_recipes)?;
    recipes::check_hidden_machine_recipes(content).map_err(in_recipes)?;
    recipes::check_no_tool_ingredients(content).map_err(in_recipes)
}

/// What loads before the kinds it names, checked once everything is in: creatures, then blocks' uses.
fn finish(mut content: Content, entity_files: &[(String, ContentId)]) -> Result<Content, ContentError> {
    check_entities(&content, entity_files)?;
    resolve_lives(&mut content, entity_files)?;
    // A block's harvest names a tool kind (forms), its `opens` a machine and its drops items.
    blocks::check_uses(&content)?;
    Ok(content)
}

/// Exactly one player, and every creature's defaults, which name wearables and items that load after it.
fn check_entities(content: &Content, entity_files: &[(String, ContentId)]) -> Result<(), ContentError> {
    let players = content.entities().filter(|entity| entity.player).count();
    if players != 1 {
        return Err(ContentError::new("entities", format!("exactly one entity type must have \"player\": true, found {players}")));
    }
    for (label, id) in entity_files {
        check_entity(&content.entities[id], content).map_err(|message| ContentError::new(label, message))?;
    }
    Ok(())
}

/// A creature's defaults, and an item that spawns it, so it can be placed from the creative item list.
fn check_entity(entity: &EntityType, content: &Content) -> Result<(), String> {
    entities::check_entity_defaults(entity, content)?;
    let spawned = content.items().any(|item| item.spawns.as_ref() == Some(&entity.id));
    if !entity.player && !spawned {
        return Err(format!("no item spawns '{}': add its spawn egg (docs/entities.md)", entity.id));
    }
    Ok(())
}

/// A creature's life names blocks and block tags, which load before it but are only worked out here.
fn resolve_lives(content: &mut Content, entity_files: &[(String, ContentId)]) -> Result<(), ContentError> {
    for (label, id) in entity_files {
        let Some(mut life) = content.entities.get_mut(id).and_then(|entity| entity.life.take()) else { continue };
        entities::resolve_life(&mut life, content).map_err(|message| ContentError::new(label, message))?;
        content.entities.get_mut(id).expect("loaded above").life = Some(life);
    }
    Ok(())
}

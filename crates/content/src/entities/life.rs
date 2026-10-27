//! How a creature lives in the world on its own: its health, how it treats
//! players (its temperament), how it bites, what it does when nothing troubles
//! it (its goals, picked by weight) and where it appears by itself (its spawn
//! rules). The server runs it (`crates/behavior`); the player has none.

use serde::Deserialize;

use super::entity_type::Walk;
use crate::Content;
use crate::content_id::ContentId;
use crate::harvest::{DropFile, ItemDrop, check_drop_items, check_drops};
pub use crate::tags::BlockSet;

pub struct Life {
    /// The most health it has; a new one starts full. Players never see it.
    pub health: f32,
    pub temperament: Temperament,
    /// How it hurts players. Every temperament but passive has one.
    pub attack: Option<Attack>,
    /// How far it notices players, in blocks: an aggressive one hunts them, others look at them.
    pub sight: f32,
    /// Which cap its natural spawns count against.
    pub category: Category,
    /// What it does when nothing troubles it, picked at random by weight among those it can do there.
    pub goals: Vec<Goal>,
    /// Where it appears by itself. None: only from its spawn egg.
    pub spawns: Vec<SpawnRule>,
    /// What it gives when killed, entries like a block's `drops`; nothing by default.
    pub drops: Vec<ItemDrop>,
}

/// How a creature treats players.
#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum Temperament {
    /// Runs away when hurt.
    Passive,
    /// Fights back when hurt.
    Neutral,
    /// Hunts the players it sees, and fights back.
    Aggressive,
}

#[derive(Clone, Copy, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Attack {
    /// Health it takes from a player per bite.
    pub damage: f32,
    /// How close it bites from, in blocks between its hitbox and the player's.
    pub reach: f32,
    /// Seconds between bites.
    pub every: f32,
}

/// The caps natural spawning keeps around each player, one per category.
#[derive(Clone, Copy, Debug, Default, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum Category {
    /// Land animals: pigs, cows, wolves.
    #[default]
    Animal,
    /// Monsters (none yet).
    Monster,
    /// Small life that makes a place feel alive: birds, fireflies.
    Ambient,
}

impl Category {
    pub const ALL: [Category; 3] = [Category::Animal, Category::Monster, Category::Ambient];
}

/// One thing a creature does on its own. A new one is a variant here plus its
/// goal in `crates/behavior` (`goals/`), registered in its `goals/mod.rs`.
#[derive(Deserialize)]
#[serde(tag = "goal", rename_all = "snake_case")]
pub enum Goal {
    /// Stands still (or hovers, flying).
    Idle(Idle),
    /// Stands and looks at a player nearby, or around.
    LookAround(LookAround),
    /// Walks (or hops) somewhere near its home.
    Wander(Wander),
    /// Eats where it stands on (or in) one of `on`.
    Graze(Graze),
    /// Sits down a while.
    Sit(Sit),
    /// Flies through a few spots in the air near its home.
    FlyAround(FlyAround),
    /// Flies to the top of a block and lands there.
    Perch(Perch),
}

impl Goal {
    /// The name its file gives it, such as `wander`.
    pub fn name(&self) -> &'static str {
        match self {
            Goal::Idle(_) => "idle",
            Goal::LookAround(_) => "look_around",
            Goal::Wander(_) => "wander",
            Goal::Graze(_) => "graze",
            Goal::Sit(_) => "sit",
            Goal::FlyAround(_) => "fly_around",
            Goal::Perch(_) => "perch",
        }
    }

    /// How often it is picked, against the creature's other goals.
    pub fn weight(&self) -> f32 {
        match self {
            Goal::Idle(goal) => goal.weight,
            Goal::LookAround(goal) => goal.weight,
            Goal::Wander(goal) => goal.weight,
            Goal::Graze(goal) => goal.weight,
            Goal::Sit(goal) => goal.weight,
            Goal::FlyAround(goal) => goal.weight,
            Goal::Perch(goal) => goal.weight,
        }
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Idle {
    #[serde(default = "one")]
    pub weight: f32,
    /// How long, at random between the two.
    #[serde(default = "short")]
    pub seconds: [f32; 2],
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct LookAround {
    #[serde(default = "one")]
    pub weight: f32,
    #[serde(default = "short")]
    pub seconds: [f32; 2],
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Wander {
    #[serde(default = "one")]
    pub weight: f32,
    /// How far from its home it goes, in blocks.
    #[serde(default = "radius")]
    pub radius: f32,
    /// Its walk speed times this.
    #[serde(default = "one")]
    pub speed: f32,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Graze {
    #[serde(default = "one")]
    pub weight: f32,
    /// What it eats: block IDs, variant IDs or block tags (`#c:dirts`), under its feet or where it stands.
    pub on: BlockSet,
    #[serde(default = "long")]
    pub seconds: [f32; 2],
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Sit {
    #[serde(default = "one")]
    pub weight: f32,
    #[serde(default = "long")]
    pub seconds: [f32; 2],
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct FlyAround {
    #[serde(default = "one")]
    pub weight: f32,
    /// How far from its home it flies, in blocks across.
    #[serde(default = "radius")]
    pub radius: f32,
    /// How high above the ground each spot is, in blocks, at random between the two.
    #[serde(default = "flight_height")]
    pub height: [f32; 2],
    /// Its fly speed times this.
    #[serde(default = "one")]
    pub speed: f32,
    /// How many spots it flies through.
    #[serde(default = "stops")]
    pub stops: u32,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Perch {
    #[serde(default = "one")]
    pub weight: f32,
    #[serde(default = "radius")]
    pub radius: f32,
    /// Blocks it lands on (IDs, variants or tags); any solid block when left out.
    #[serde(default)]
    pub on: BlockSet,
}

fn one() -> f32 {
    1.0
}
fn short() -> [f32; 2] {
    [2.0, 6.0]
}
fn long() -> [f32; 2] {
    [4.0, 10.0]
}
fn radius() -> f32 {
    12.0
}
fn flight_height() -> [f32; 2] {
    [2.0, 8.0]
}
fn stops() -> u32 {
    3
}
fn sight() -> f32 {
    16.0
}
fn single() -> [u32; 2] {
    [1, 1]
}

/// Where a creature may appear by itself: standing on `ground`, in one of
/// `biomes` (any when left out), at `time`, near `near`. Natural spawning picks
/// among every creature's matching rules by weight.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SpawnRule {
    /// What it stands on: block IDs, variant IDs or block tags.
    pub ground: BlockSet,
    #[serde(default)]
    pub biomes: Option<Vec<ContentId>>,
    #[serde(default)]
    pub time: SpawnTime,
    /// How many appear together, at random between the two.
    #[serde(default = "single")]
    pub group: [u32; 2],
    #[serde(default = "one")]
    pub weight: f32,
    /// Only within `within` blocks of one of `blocks` (frogs near water).
    #[serde(default)]
    pub near: Option<Near>,
}

#[derive(Clone, Copy, Debug, Default, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum SpawnTime {
    #[default]
    Any,
    Day,
    Night,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Near {
    pub blocks: BlockSet,
    pub within: u32,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub(super) struct LifeFile {
    health: f32,
    temperament: Temperament,
    #[serde(default)]
    attack: Option<Attack>,
    #[serde(default = "sight")]
    sight: f32,
    #[serde(default)]
    category: Category,
    goals: Vec<Goal>,
    #[serde(default)]
    spawns: Vec<SpawnRule>,
    #[serde(default)]
    drops: Vec<DropFile>,
}

/// Checks what can be checked before blocks' tags load; `resolve_life` finishes the block names.
pub(super) fn parse_life(file: LifeFile, walk: &Walk, content: &Content) -> Result<Life, String> {
    check_numbers(&file)?;
    check_temperament(&file)?;
    check_goals(&file.goals, walk)?;
    check_spawns(&file.spawns, content)?;
    let drops = check_drops(&file.drops).map_err(|message| format!("'life.drops' {message}"))?;
    Ok(Life {
        health: file.health,
        temperament: file.temperament,
        attack: file.attack,
        sight: file.sight,
        category: file.category,
        goals: file.goals,
        spawns: file.spawns,
        drops,
    })
}

fn check_numbers(file: &LifeFile) -> Result<(), String> {
    if !(file.health.is_finite() && file.health > 0.0) {
        return Err(format!("'life.health' must be above 0, found {}", file.health));
    }
    if !(file.sight.is_finite() && file.sight > 0.0) {
        return Err(format!("'life.sight' must be above 0 blocks, found {}", file.sight));
    }
    Ok(())
}

/// Every temperament but passive bites, so it needs an attack.
fn check_temperament(file: &LifeFile) -> Result<(), String> {
    match (&file.attack, file.temperament) {
        (None, Temperament::Neutral | Temperament::Aggressive) => {
            Err(format!("'life.attack': a {:?} creature needs an attack", file.temperament).to_lowercase())
        }
        (Some(attack), _) => check_attack(attack),
        (None, Temperament::Passive) => Ok(()),
    }
}

fn check_goals(goals: &[Goal], walk: &Walk) -> Result<(), String> {
    if goals.is_empty() {
        return Err("'life.goals' needs at least one goal".to_string());
    }
    for goal in goals {
        check_goal(goal, walk).map_err(|message| format!("'life.goals' {}: {message}", goal.name()))?;
    }
    Ok(())
}

fn check_spawns(spawns: &[SpawnRule], content: &Content) -> Result<(), String> {
    for (index, rule) in spawns.iter().enumerate() {
        check_spawn(rule, content).map_err(|message| format!("'life.spawns' rule {}: {message}", index + 1))?;
    }
    Ok(())
}

/// Works out the blocks every block list of a creature's life names, once blocks and tags are loaded, and checks its
/// drops name items.
pub(crate) fn resolve_life(life: &mut Life, content: &Content) -> Result<(), String> {
    resolve_goals(&mut life.goals, content)?;
    resolve_spawns(&mut life.spawns, content)?;
    check_drop_items(&life.drops, content).map_err(|message| format!("'life.drops': {message}"))
}

fn resolve_goals(goals: &mut [Goal], content: &Content) -> Result<(), String> {
    for goal in goals {
        let name = goal.name();
        let on = match goal {
            Goal::Graze(graze) => &mut graze.on,
            Goal::Perch(perch) => &mut perch.on,
            _ => continue,
        };
        on.resolve(content).map_err(|message| format!("'life.goals' {name} 'on': {message}"))?;
    }
    Ok(())
}

fn resolve_spawns(spawns: &mut [SpawnRule], content: &Content) -> Result<(), String> {
    for (index, rule) in spawns.iter_mut().enumerate() {
        let number = index + 1;
        rule.ground.resolve(content).map_err(|message| format!("'life.spawns' rule {number} 'ground': {message}"))?;
        if let Some(near) = &mut rule.near {
            near.blocks.resolve(content).map_err(|message| format!("'life.spawns' rule {number} 'near': {message}"))?;
        }
    }
    Ok(())
}

fn check_attack(attack: &Attack) -> Result<(), String> {
    let fine = |value: f32| value.is_finite() && value > 0.0;
    if !(fine(attack.damage) && fine(attack.reach) && fine(attack.every)) {
        return Err("'life.attack' needs a damage, a reach and an every above 0".to_string());
    }
    Ok(())
}

fn check_goal(goal: &Goal, walk: &Walk) -> Result<(), String> {
    if !(goal.weight().is_finite() && goal.weight() > 0.0) {
        return Err(format!("'weight' must be above 0, found {}", goal.weight()));
    }
    match goal {
        Goal::Idle(Idle { seconds, .. }) | Goal::LookAround(LookAround { seconds, .. }) | Goal::Sit(Sit { seconds, .. }) => check_seconds(*seconds),
        Goal::Graze(graze) => {
            if graze.on.is_empty() {
                return Err("'on' must name what it eats".to_string());
            }
            check_seconds(graze.seconds)
        }
        Goal::Wander(wander) => {
            check_radius(wander.radius)?;
            check_speed(wander.speed)
        }
        Goal::FlyAround(fly) => {
            check_flies(walk)?;
            check_radius(fly.radius)?;
            check_speed(fly.speed)?;
            let [low, high] = fly.height;
            if !(low.is_finite() && high.is_finite() && 0.0 <= low && low <= high) {
                return Err(format!("'height' must be two heights from low to high, found {:?}", fly.height));
            }
            if !(1..=8).contains(&fly.stops) {
                return Err(format!("'stops' must be from 1 to 8, found {}", fly.stops));
            }
            Ok(())
        }
        Goal::Perch(perch) => {
            check_flies(walk)?;
            check_radius(perch.radius)
        }
    }
}

fn check_seconds([low, high]: [f32; 2]) -> Result<(), String> {
    if !(low.is_finite() && high.is_finite() && 0.0 < low && low <= high) {
        return Err(format!("'seconds' must be two durations above 0, from short to long, found [{low}, {high}]"));
    }
    Ok(())
}

fn check_radius(radius: f32) -> Result<(), String> {
    if !(radius.is_finite() && (1.0..=64.0).contains(&radius)) {
        return Err(format!("'radius' must be from 1 to 64 blocks, found {radius}"));
    }
    Ok(())
}

fn check_speed(speed: f32) -> Result<(), String> {
    if !(speed.is_finite() && speed > 0.0 && speed <= 4.0) {
        return Err(format!("'speed' must be above 0 and at most 4, found {speed}"));
    }
    Ok(())
}

fn check_flies(walk: &Walk) -> Result<(), String> {
    if walk.fly_speed.is_none() {
        return Err("needs a 'movement.walk.fly_speed'".to_string());
    }
    Ok(())
}

fn check_spawn(rule: &SpawnRule, content: &Content) -> Result<(), String> {
    if rule.ground.is_empty() {
        return Err("'ground' must name what it stands on".to_string());
    }
    if let Some(biomes) = &rule.biomes
        && let Some(biome) = biomes.iter().find(|biome| content.biome(biome.as_str()).is_none())
    {
        return Err(format!("'biomes': there is no biome '{biome}'"));
    }
    let [low, high] = rule.group;
    if !(1 <= low && low <= high && high <= 8) {
        return Err(format!("'group' must be two counts from 1 to 8, small first, found [{low}, {high}]"));
    }
    if !(rule.weight.is_finite() && rule.weight > 0.0) {
        return Err(format!("'weight' must be above 0, found {}", rule.weight));
    }
    if let Some(near) = &rule.near
        && (near.blocks.is_empty() || !(1..=16).contains(&near.within))
    {
        return Err("'near' needs blocks and a 'within' from 1 to 16 blocks".to_string());
    }
    Ok(())
}

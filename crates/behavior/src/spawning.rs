//! Natural spawning: which creature appears at a spot by itself, from every
//! creature's spawn rules (`life.spawns`), and where each of its group stands.
//! The caller picks spots around players and keeps each category under its cap.

use content::{Category, Content, ContentId, EntityType, SpawnRule, SpawnTime};

use crate::dice::Dice;
use crate::path::{self, Walker, center};
use crate::senses::Senses;

/// How far from the first the rest of a group stand, in blocks.
const GROUP_SPREAD: f64 = 3.0;

/// A creature appearing, with its group.
pub struct Birth<'c> {
    pub entity: &'c EntityType,
    /// Where each one's feet are.
    pub feet: Vec<[f64; 3]>,
}

/// Which creature of `category` appears with its feet in block `at` (standing on the block below), at night or
/// not, or None when no rule allows one there. `biome` names the biome there; it is asked at most once, and only when
/// a rule names biomes.
pub fn choose<'c>(
    content: &'c Content,
    category: Category,
    senses: &impl Senses,
    at: [i32; 3],
    night: bool,
    biome: &mut dyn FnMut() -> Option<ContentId>,
    dice: &mut Dice,
) -> Option<Birth<'c>> {
    let ground = senses.variant([at[0], at[1] - 1, at[2]])?.to_string();
    let mut here: Option<Option<ContentId>> = None;
    let mut rules: Vec<(&'c EntityType, &'c SpawnRule)> = Vec::new();
    for entity in content.entities() {
        let Some(life) = entity.life.as_ref().filter(|life| life.category == category) else { continue };
        for rule in &life.spawns {
            if !(rule.ground.contains(&ground) && at_time(rule.time, night)) {
                continue;
            }
            if let Some(biomes) = &rule.biomes {
                let biome = here.get_or_insert_with(&mut *biome);
                if !biome.as_ref().is_some_and(|biome| biomes.contains(biome)) {
                    continue;
                }
            }
            if rule.near.as_ref().is_some_and(|near| !is_near(senses, at, &near.blocks, near.within as i32)) {
                continue;
            }
            rules.push((entity, rule));
        }
    }
    let weights: Vec<f64> = rules.iter().map(|(_, rule)| f64::from(rule.weight)).collect();
    let (entity, rule) = rules[dice.weighted(&weights)?];
    let walker = Walker::of(&entity.body);
    if !path::stands(senses, walker, at) {
        return None;
    }
    let mut feet = vec![center(at)];
    for _ in 1..dice.count(rule.group) {
        let near = [
            (f64::from(at[0]) + dice.between(-GROUP_SPREAD, GROUP_SPREAD)).floor() as i32,
            at[1],
            (f64::from(at[2]) + dice.between(-GROUP_SPREAD, GROUP_SPREAD)).floor() as i32,
        ];
        if let Some(spot) = path::standing_near(senses, walker, near, 2, 2) {
            feet.push(center(spot));
        }
    }
    Some(Birth { entity, feet })
}

fn at_time(time: SpawnTime, night: bool) -> bool {
    match time {
        SpawnTime::Any => true,
        SpawnTime::Day => !night,
        SpawnTime::Night => night,
    }
}

/// Whether one of `blocks` lies within `within` blocks across (and two up or down) of `at`.
fn is_near(senses: &impl Senses, at: [i32; 3], blocks: &content::BlockSet, within: i32) -> bool {
    (-within..=within).any(|dx| {
        (-within..=within).any(|dz| (-2..=1).any(|dy| senses.variant([at[0] + dx, at[1] + dy, at[2] + dz]).is_some_and(|variant| blocks.contains(variant))))
    })
}

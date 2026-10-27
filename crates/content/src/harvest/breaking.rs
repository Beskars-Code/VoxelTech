//! What a block needs to be harvested, and the shared rules for breaking it with what is held.

use serde::Deserialize;

use super::tool::Tool;
use crate::blocks::Hardness;

/// How many times longer a block that needs a tool (level 1 and up) takes to break without the right one.
const WITHOUT_TOOL: f32 = 3.0;

/// The tool a block wants (`"harvest": { "tool": "pickaxe", "level": 1 }`). Level 0: that kind only breaks it
/// faster, and anything breaks it. Level 1 and up: only that kind at that harvest level or higher makes it drop;
/// anything else breaks it slower and it drops nothing. A block without one drops for any tool.
#[derive(Clone, Debug, PartialEq, Eq, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Harvest {
    /// A tool kind some tool form defines, such as `pickaxe`.
    pub tool: String,
    #[serde(default)]
    pub level: u32,
}

impl Harvest {
    /// The held tool, when it is the right kind at a high enough level.
    fn right_tool<'a>(&self, tool: Option<&'a Tool>) -> Option<&'a Tool> {
        tool.filter(|tool| tool.kind == self.tool && tool.harvest >= self.level)
    }
}

/// How long breaking a block of hardness `hardness` takes in survival with `tool` in hand (or nothing): its
/// hardness divided by the right tool's speed, its hardness times `WITHOUT_TOOL` when it needs a tool it lacks,
/// else its hardness. Unbreakable stays unbreakable.
pub fn break_time(hardness: Hardness, harvest: Option<&Harvest>, tool: Option<&Tool>) -> Hardness {
    let (Hardness::Seconds(seconds), Some(harvest)) = (hardness, harvest) else { return hardness };
    let seconds = match harvest.right_tool(tool) {
        Some(tool) => seconds / tool.speed,
        None if harvest.level >= 1 => seconds * WITHOUT_TOOL,
        None => seconds,
    };
    Hardness::Seconds(seconds)
}

/// Whether breaking a block with `tool` in hand (or nothing) gives its drops.
pub fn harvests(harvest: Option<&Harvest>, tool: Option<&Tool>) -> bool {
    harvest.is_none_or(|harvest| harvest.level == 0 || harvest.right_tool(tool).is_some())
}

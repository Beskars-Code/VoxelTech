//! Tools in hand: what the item in a hotbar slot does as a tool, and its wear. Each use in survival (a block broken,
//! a creature hit) adds 1 wear, and the tool breaks (its stack goes) once its wear reaches its durability.

use content::Tool;
use spacetimedb::{Identity, ReducerContext};

use super::container::{ContainerKind, ItemStack, container_of_kind, item_stack, stack_at};
use crate::definitions::content;
use crate::players::{GameMode, abilities_of};

/// A tool a player holds, and the stack it is.
pub struct HeldTool {
    player: Identity,
    stack: ItemStack,
    pub tool: &'static Tool,
}

/// The tool in one of a player's hotbar slots; `None` for an empty slot or an item that is not a tool (a bare hand).
pub fn held_tool(ctx: &ReducerContext, player: Identity, slot: u32) -> Result<Option<HeldTool>, String> {
    let hotbar = container_of_kind(ctx, player, ContainerKind::Hotbar)?;
    let Some(stack) = stack_at(ctx, hotbar.id, slot) else { return Ok(None) };
    let Some(tool) = content().item(&stack.item).and_then(|item| item.tool.as_ref()) else { return Ok(None) };
    Ok(Some(HeldTool { player, stack, tool }))
}

impl HeldTool {
    /// Spends one use in survival: 1 more wear, and the tool breaks when that reaches its durability. In creative
    /// tools never wear.
    pub fn use_once(self, ctx: &ReducerContext) {
        if abilities_of(ctx, self.player).game_mode == GameMode::Creative {
            return;
        }
        let wear = self.stack.wear + 1;
        if wear >= self.tool.durability {
            ctx.db.item_stack().id().delete(self.stack.id);
        } else {
            ctx.db.item_stack().id().update(ItemStack { wear, ..self.stack });
        }
    }
}

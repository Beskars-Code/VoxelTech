//! Which containers a player may use: their own, and a placed block's (a chest's, a furnace's) while its block is
//! within their reach; and what they may put where: what the container's kind takes in that slot and, in a placed
//! block's, what its slots are for (`machines::SlotRole`).

use spacetimedb::ReducerContext;

use super::container::{Container, find_container};
use crate::machines::{check_block_container, role_of};

/// A container the caller may use, or an error naming why not.
pub(super) fn usable_container(ctx: &ReducerContext, id: u64) -> Result<Container, String> {
    let container = find_container(ctx, id).ok_or_else(|| format!("there is no container {id}"))?;
    if container.owner == ctx.sender() {
        return Ok(container);
    }
    if !container.is_block_container(ctx) {
        return Err(format!("container {id} is not yours"));
    }
    check_block_container(ctx, id)?;
    Ok(container)
}

/// Whether the caller may put the item in a slot of a container: its kind takes it there and, in a placed block's
/// container, its role does.
pub(super) fn may_put(ctx: &ReducerContext, container: &Container, slot: u32, item: &str) -> bool {
    container.kind.accepts(slot, item) && role_of(ctx, container.id).is_none_or(|role| role.takes_from_player(item))
}

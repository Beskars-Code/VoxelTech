//! Who may use a placed block: anyone whose location, as the server last saw it, has the block within the reach
//! breaking it takes (`world::check_reach`). Its slots then work like their own, as their role allows.

use content::Opens;
use spacetimedb::ReducerContext;

use super::{BlockEntity, SlotRole, block_container, block_entity};
use crate::world::check_reach;

/// Refuses a container unless it is a placed block's whose block is within the caller's reach.
pub fn check_block_container(ctx: &ReducerContext, container: u64) -> Result<(), String> {
    let row = ctx.db.block_container().container().find(container).ok_or_else(|| format!("container {container} is not yours"))?;
    let entity = ctx.db.block_entity().id().find(row.entity).ok_or("that block is gone")?;
    reaches(ctx, &entity)
}

/// What a placed block's container's slots are for; `None` for any other container.
pub fn role_of(ctx: &ReducerContext, container: u64) -> Option<SlotRole> {
    ctx.db.block_container().container().find(container).map(|row| row.role)
}

/// Whether `bench` (a `block_entity` ID) is a placed workbench within the caller's reach.
pub fn at_workbench(ctx: &ReducerContext, bench: u64) -> bool {
    let Some(entity) = ctx.db.block_entity().id().find(bench) else { return false };
    entity.opens() == Some(&Opens::Workbench) && reaches(ctx, &entity).is_ok()
}

fn reaches(ctx: &ReducerContext, entity: &BlockEntity) -> Result<(), String> {
    check_reach(ctx, entity.world_id, [entity.x, entity.y, entity.z])
}

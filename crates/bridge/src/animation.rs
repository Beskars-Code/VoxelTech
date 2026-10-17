//! Creature animation for the game: one `VtAnimator` per creature, stepped
//! each frame with what the game sees it doing, placing its part meshes.

use animation::{Animator, Observed};

use crate::gameplay::{VtGameplay, entity};

pub struct VtAnimator(Animator);

/// What the game sees a creature doing this frame (see `animation::Observed`).
#[repr(C)]
pub struct VtObserved {
    velocity: [f32; 3],
    on_ground: bool,
    flying: bool,
    swinging: bool,
    look_yaw: f32,
    look_pitch: f32,
    actions: u32,
}

/// Where one part's mesh goes (see `animation::Placement`).
#[repr(C)]
pub struct VtPlacement {
    axes: [[f32; 3]; 3],
    at: [f32; 3],
}

#[unsafe(no_mangle)]
pub extern "C" fn vt_animator_new(seed: u32) -> *mut VtAnimator {
    Box::into_raw(Box::new(VtAnimator(Animator::new(seed))))
}

/// # Safety
/// `animator` must come from `vt_animator_new` and not be used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_animator_free(animator: *mut VtAnimator) {
    if !animator.is_null() {
        drop(unsafe { Box::from_raw(animator) });
    }
}

/// Moves the creature's animation on and places its parts; returns the yaw its body faces.
///
/// # Safety
/// `animator` and `gameplay` must be live, `entity` in range, and `out_parts` hold the entity's part count.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn vt_animator_step(
    animator: *mut VtAnimator,
    gameplay: *const VtGameplay,
    entity_index: u32,
    seconds: f32,
    observed: *const VtObserved,
    out_parts: *mut VtPlacement,
) -> f32 {
    let entity = entity(unsafe { &*gameplay }, entity_index);
    let seen = unsafe { &*observed };
    let observed = Observed {
        velocity: seen.velocity,
        on_ground: seen.on_ground,
        flying: seen.flying,
        swinging: seen.swinging,
        look_yaw: seen.look_yaw,
        look_pitch: seen.look_pitch,
        actions: seen.actions,
    };
    let step = unsafe { &mut *animator }.0.step(entity, seconds, &observed);
    for (index, placement) in animation::pose(entity, &step.inputs).into_iter().enumerate() {
        unsafe { *out_parts.add(index) = VtPlacement { axes: placement.axes, at: placement.at } };
    }
    step.body_yaw
}

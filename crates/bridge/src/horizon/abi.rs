//! C layouts mirrored from voxeltech_bridge.h. Borrowed bytes are parsed in boundary.rs.

use std::ffi::c_void;

pub use super::volume::{CellFacing as VtHorizonEditedFacing, CellPart as VtHorizonEditedPart};

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtHorizonRun {
    pub bottom: u16, pub top: u16, pub number: u16, pub part: u16,
    pub facing: u8, pub reserved: u8,
}

#[repr(C)]
pub struct VtHorizonEditedSection {
    pub chunk_x: i32, pub chunk_z: i32, pub level: i32,
    pub blocks: *const u16,
    pub facings: *const VtHorizonEditedFacing, pub facing_count: usize,
    pub parts: *const VtHorizonEditedPart, pub part_count: usize,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtHorizonVolumeView {
    pub tile_x: i32, pub tile_z: i32,
    pub level: u32, pub height: u32, pub provenance: u32,
    pub column_offsets: *const u32, pub runs: *const VtHorizonRun, pub run_count: usize,
}

#[repr(C)]
pub struct VtHorizonSourceRequest {
    pub tile_x: i32, pub tile_z: i32, pub level: u32,
    pub sections: *const VtHorizonEditedSection, pub section_count: usize,
    pub children: *const VtHorizonVolumeView, pub max_runs: usize,
}

#[repr(C)]
pub struct VtHorizonOwnedVolume { pub volume: VtHorizonVolumeView, pub owner: *mut c_void }

#[repr(C)]
#[derive(Clone, Copy)]
pub struct VtHorizonFace { pub origin: u32, pub extent: u32, pub height_and_tile: u32, pub color: u32 }

#[repr(C)]
pub struct VtHorizonMeshRequest { pub volume: VtHorizonVolumeView, pub max_faces: usize }

#[repr(C)]
pub struct VtHorizonOwnedFaces {
    pub solid: *const VtHorizonFace, pub solid_count: usize,
    pub cutout: *const VtHorizonFace, pub cutout_count: usize,
    pub water: *const VtHorizonFace, pub water_count: usize,
    pub min_height: f32, pub max_height: f32, pub coarsening_error: f32,
    pub flags: u32, pub owner: *mut c_void,
}

const _: () = {
    assert!(size_of::<VtHorizonRun>() == 10 && align_of::<VtHorizonRun>() == 2);
    assert!(size_of::<VtHorizonEditedFacing>() == 4 && align_of::<VtHorizonEditedFacing>() == 2);
    assert!(size_of::<VtHorizonEditedPart>() == 4 && align_of::<VtHorizonEditedPart>() == 2);
    assert!(size_of::<VtHorizonFace>() == 16 && align_of::<VtHorizonFace>() == 4);
    assert!(std::mem::offset_of!(VtHorizonRun, facing) == 8);
    assert!(std::mem::offset_of!(VtHorizonFace, color) == 12);
};

#[cfg(target_pointer_width = "64")]
const _: () = {
    assert!(size_of::<VtHorizonEditedSection>() == 56);
    assert!(size_of::<VtHorizonVolumeView>() == 48);
    assert!(size_of::<VtHorizonSourceRequest>() == 48);
    assert!(size_of::<VtHorizonOwnedVolume>() == 56);
    assert!(size_of::<VtHorizonMeshRequest>() == 56);
    assert!(size_of::<VtHorizonOwnedFaces>() == 72);
    assert!(align_of::<VtHorizonOwnedFaces>() == 8);
    assert!(std::mem::offset_of!(VtHorizonVolumeView, column_offsets) == 24);
    assert!(std::mem::offset_of!(VtHorizonEditedSection, blocks) == 16);
    assert!(std::mem::offset_of!(VtHorizonOwnedFaces, min_height) == 48);
    assert!(std::mem::offset_of!(VtHorizonOwnedFaces, max_height) == 52);
    assert!(std::mem::offset_of!(VtHorizonOwnedFaces, coarsening_error) == 56);
    assert!(std::mem::offset_of!(VtHorizonOwnedFaces, flags) == 60);
    assert!(std::mem::offset_of!(VtHorizonOwnedFaces, owner) == 64);
};

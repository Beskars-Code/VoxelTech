//! Tables nothing uses any more. A publish cannot remove a table that still
//! holds rows, so each stays declared until the next wipe
//! (`spacetime publish --delete-data`), when it is deleted from here.

use spacetimedb::{Identity, Timestamp};

/// The old speed check's last report per player. Never read or written.
#[spacetimedb::table(accessor = last_report)]
pub struct LastReport {
    #[primary_key]
    pub identity: Identity,
    pub at: Timestamp,
    #[default(0.0)]
    pub across: f64,
    #[default(0.0)]
    pub up: f64,
}

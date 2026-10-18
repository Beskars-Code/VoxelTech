//! The project-wide lease and maintenance pause shared by manual and managed followers.

use std::fs::{self, File};
use std::path::Path;

const DIRECTORY: &str = "Saved/Worldgen/Follow";
const PAUSED: &str = "Saved/Worldgen/Follow/paused";

pub struct Control {
    _lease: File,
}

impl Control {
    pub fn acquire() -> Result<Option<Self>, String> {
        fs::create_dir_all(DIRECTORY).map_err(|err| err.to_string())?;
        if Self::pause_requested()? {
            return Ok(None);
        }
        let lease = File::options().read(true).write(true).create(true).truncate(false)
            .open(Path::new(DIRECTORY).join("worker.lock")).map_err(|err| err.to_string())?;
        lease.try_lock().map_err(|err| format!("another follower is running: {err}"))?;
        if Self::pause_requested()? {
            return Ok(None);
        }
        Ok(Some(Self { _lease: lease }))
    }

    pub fn pause_requested() -> Result<bool, String> {
        Path::new(PAUSED).try_exists().map_err(|err| format!("reading follower pause: {err}"))
    }
}

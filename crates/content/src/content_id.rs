use std::borrow::Borrow;
use std::fmt;

use serde::Deserialize;

/// A namespaced ID such as `voxeltech:terra`, for world types, veins, features and biomes.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord, Hash, Deserialize)]
#[serde(try_from = "String")]
pub struct ContentId(String);

impl TryFrom<String> for ContentId {
    type Error = String;

    fn try_from(text: String) -> Result<Self, String> {
        if valid_namespaced(&text) {
            return Ok(Self(text));
        }
        Err(format!("'{text}' is not a valid ID: use 'namespace:name' with lowercase letters, digits and underscores"))
    }
}

impl ContentId {
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Borrow<str> for ContentId {
    fn borrow(&self) -> &str {
        &self.0
    }
}

impl fmt::Display for ContentId {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

pub(crate) fn valid_namespaced(text: &str) -> bool {
    text.split_once(':').is_some_and(|(namespace, name)| valid_id_part(namespace) && valid_id_part(name))
}

pub(crate) fn valid_id_part(part: &str) -> bool {
    !part.is_empty() && part.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == '_')
}

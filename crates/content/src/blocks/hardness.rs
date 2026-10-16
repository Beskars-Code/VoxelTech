use serde::Deserialize;

/// How long a block takes to break by hand in survival. Creative breaks
/// every block at once, unbreakable ones included.
#[derive(Clone, Copy, Debug, PartialEq, Deserialize)]
#[serde(untagged)]
pub enum Hardness {
    /// Seconds by hand, 0 or more.
    Seconds(f32),
    /// Never breaks, such as bedrock: written `"unbreakable"`.
    Unbreakable(Unbreakable),
}

#[derive(Clone, Copy, Debug, PartialEq, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Unbreakable {
    Unbreakable,
}

impl Hardness {
    /// Plants break at once, other blocks in a second, unless the file says otherwise.
    pub(crate) fn default_for(plant: bool) -> Self {
        Hardness::Seconds(if plant { 0.0 } else { 1.0 })
    }

    pub(crate) fn check(self) -> Result<Self, String> {
        match self {
            Hardness::Seconds(seconds) if !(seconds.is_finite() && (0.0..=600.0).contains(&seconds)) => {
                Err(format!("'hardness' must be from 0 to 600 seconds or \"unbreakable\", found {seconds}"))
            }
            _ => Ok(self),
        }
    }

    pub fn is_unbreakable(self) -> bool {
        matches!(self, Hardness::Unbreakable(_))
    }
}

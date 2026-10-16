use std::collections::HashMap;

/// The server's block palette: variant ID to the number sections store.
pub struct Palette {
    numbers: HashMap<String, u16>,
}

impl Palette {
    pub fn new(rows: impl IntoIterator<Item = (String, u16)>) -> Self {
        Self { numbers: rows.into_iter().collect() }
    }

    pub fn number(&self, variant: &str) -> Result<u16, String> {
        self.numbers
            .get(variant)
            .copied()
            .ok_or_else(|| format!("the server has no palette number for '{variant}', republish the module"))
    }
}

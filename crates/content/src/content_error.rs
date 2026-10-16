use std::fmt;

/// A content file that could not be loaded, with the reason.
#[derive(Debug)]
pub struct ContentError {
    pub file: String,
    pub message: String,
}

impl ContentError {
    pub(crate) fn new(file: impl fmt::Display, message: impl fmt::Display) -> Self {
        Self { file: file.to_string(), message: message.to_string() }
    }
}

impl fmt::Display for ContentError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}: {}", self.file, self.message)
    }
}

impl std::error::Error for ContentError {}

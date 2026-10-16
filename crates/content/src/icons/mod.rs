//! Pixel-art icons for the game's screens (a heart beside health, a sun for
//! clear weather). A new icon is one file in `definitions/icons/`; stats and
//! weather types name the icon they show.

mod icon;

pub use icon::{Icon, LARGEST_ICON};
pub(crate) use icon::parse_icon;

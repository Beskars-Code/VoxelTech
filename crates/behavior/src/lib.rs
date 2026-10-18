//! What creatures decide to do. Each creature's `life` section (`crates/content`)
//! gives its health, temperament, goals and spawn rules; this crate turns those
//! into plans: a route to walk, hop or fly (`movement::Route`), what to do once
//! there (sit, eat, look at a player), and bites.
//!
//! It reads the world only through [`Senses`] and changes nothing itself: the
//! caller stores the plans. The server module runs it on a timer today; a
//! separate trusted program could run the same code and send the plans to the
//! server instead.
//!
//! - [`think`]: what a creature does next, called whenever it is due to think again.
//! - [`hurt`]: a player hit it.
//! - [`spawning::choose`]: which creatures appear by themselves at a spot.
//!
//! A new thing to do is a goal (`goals/`), a new way to treat players a
//! temperament (`reactions/`).

mod dice;
mod flight;
mod goals;
mod mind;
mod path;
mod plan;
mod reactions;
mod senses;
pub mod spawning;
mod think;

pub use dice::Dice;
pub use mind::{Feeling, Mind};
pub use plan::Plan;
pub use reactions::{Hurt, hurt};
pub use senses::{Block, PlayerId, Seen, Senses};
pub use think::{Creature, Thought, think};

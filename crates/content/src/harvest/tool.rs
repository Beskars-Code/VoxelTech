/// What a tool item does: which blocks it harvests and how fast, how long it lasts and how hard it hits. A
/// material's tool form makes one (`materials/`): the kind from the form, the rest from the material.
#[derive(Clone, Debug, PartialEq)]
pub struct Tool {
    /// The kind of tool, such as `pickaxe`: blocks name it in their `harvest`.
    pub kind: String,
    /// The highest harvest level it reaches: a block needing level 2 drops only for level 2 and up.
    pub harvest: u32,
    /// How many times faster it breaks blocks of its kind than a bare hand, above 0.
    pub speed: f32,
    /// How many uses it lasts, at least 1.
    pub durability: u32,
    /// Health one hit takes from a creature.
    pub damage: f32,
}

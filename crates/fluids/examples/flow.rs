//! Pours one source of a fluid on flat ground (or `--height` blocks above it), flows it until it
//! settles, and prints the ground layer from above: `S` source, `F` falling, 1 to 7 flowing amounts,
//! `#` a block a reaction made. `--meets <fluid>` puts a source of another fluid 4 blocks east, to
//! see a reaction. Run it before and after changing a fluid's `flow`:
//! `cargo run -q --manifest-path crates/Cargo.toml -p voxeltech-fluids --example flow -- voxeltech:lava`

use std::cell::RefCell;
use std::collections::{BTreeSet, HashMap};
use std::path::Path;

use content::FluidState;
use fluids::{Becomes, Cell, Cells, FluidCell, Rules, step};

/// How far the flat ground reaches from the source, in blocks.
const GROUND: i64 = 12;
const AROUND: [[i64; 3]; 7] = [[0, 0, 0], [1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]];

/// Open air over solid ground at height 0, with what flowing changed.
#[derive(Default)]
struct Ground {
    cells: RefCell<HashMap<[i64; 3], Cell>>,
}

impl Cells for Ground {
    fn cell(&self, at: [i64; 3]) -> Cell {
        let ground = at[1] <= 0 || at[0].abs() > GROUND || at[2].abs() > GROUND;
        self.cells.borrow().get(&at).copied().unwrap_or(if ground { Cell::Closed } else { Cell::Open })
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let fluid_id = args.first().map_or("voxeltech:water", String::as_str);
    let option = |name: &str| args.iter().position(|arg| arg == name).and_then(|index| args.get(index + 1));
    let height: i64 = option("--height").map_or(1, |text| text.parse().expect("--height takes a number"));
    let content = content::load_content(Path::new("definitions")).unwrap_or_else(|err| panic!("{err}"));
    let rules = Rules::new(&content);
    let fluid = rules.key(fluid_id).unwrap_or_else(|| panic!("there is no fluid {fluid_id}"));
    let ground = Ground::default();
    let mut sources = vec![[0, height, 0]];
    ground.cells.borrow_mut().insert([0, height, 0], Cell::Fluid(FluidCell { fluid, state: FluidState::Source }));
    if let Some(other) = option("--meets") {
        let other = rules.key(other).unwrap_or_else(|| panic!("there is no fluid {other}"));
        ground.cells.borrow_mut().insert([4, 1, 0], Cell::Fluid(FluidCell { fluid: other, state: FluidState::Source }));
        sources.push([4, 1, 0]);
    }
    let steps = flow(&rules, &ground, sources);
    println!("{fluid_id}: settled after {steps} steps (spreads {} cells over flat ground)", rules.fluid(fluid).spread());
    print_layer(&ground, 1);
}

/// Steps the waiting cells until none is left, waking the fluid around each change, as the server does.
fn flow(rules: &Rules, ground: &Ground, start: Vec<[i64; 3]>) -> usize {
    let mut waiting: BTreeSet<[i64; 3]> = start.into_iter().collect();
    let mut steps = 0;
    while let Some(at) = waiting.pop_first() {
        steps += 1;
        for change in step(rules, ground, at) {
            let cell = match change.becomes {
                Becomes::Empty => Cell::Open,
                Becomes::Fluid(cell) => Cell::Fluid(cell),
                Becomes::Block(_) => Cell::Closed,
            };
            ground.cells.borrow_mut().insert(change.at, cell);
            let near = AROUND.map(|offset| [change.at[0] + offset[0], change.at[1] + offset[1], change.at[2] + offset[2]]);
            waiting.extend(near.into_iter().filter(|&near| matches!(ground.cell(near), Cell::Fluid(_))));
        }
    }
    steps
}

fn print_layer(ground: &Ground, y: i64) {
    for z in -9..=9 {
        let line: String = (-9..=9)
            .map(|x| match ground.cell([x, y, z]) {
                Cell::Fluid(FluidCell { state: FluidState::Source, .. }) => 'S',
                Cell::Fluid(FluidCell { state: FluidState::Falling, .. }) => 'F',
                Cell::Fluid(FluidCell { state: FluidState::Flowing(amount), .. }) => char::from(b'0' + amount),
                Cell::Closed => '#',
                Cell::Open => '.',
            })
            .collect();
        println!("{line}");
    }
}

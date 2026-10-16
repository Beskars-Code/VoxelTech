/// Merges equal values in a `width` by `height` face mask (0 is no face) into
/// as few rectangles as it can (greedy meshing) and calls
/// `emit(u, v, width, height, value)` for each. Clears the mask as it goes.
/// The mask must contain `width * height` cells.
pub fn merge_faces(mask: &mut [u32], width: usize, height: usize, mut emit: impl FnMut(usize, usize, usize, usize, u32)) {
    for v in 0..height {
        let mut u = 0;
        while u < width {
            let color = mask[u + width * v];
            if color == 0 {
                u += 1;
                continue;
            }
            let run = (u..width).take_while(|&k| mask[k + width * v] == color).count();
            let rows = (v..height).take_while(|&row| (u..u + run).all(|k| mask[k + width * row] == color)).count();
            for row in v..v + rows {
                mask[u + width * row..u + run + width * row].fill(0);
            }
            emit(u, v, run, rows, color);
            u += run;
        }
    }
}

//! Turns an icon's supersampled colors into its pixels: a thin dark outline
//! around the silhouette, then each pixel the average of its samples, so
//! edges are smooth and nothing shimmers at small sizes.

use content::Rgb;

/// The outline's color and opacity: dark enough to part the icon from a light slot.
const OUTLINE: Rgb = [12, 14, 18];
const OUTLINE_ALPHA: f32 = 0.85;

/// `samples` (`size * supersample` wide, rows top to bottom) outlined `outline` samples wide
/// and averaged down to `size` by `size` RGBA8. Clear pixels keep the outline's color, so
/// filtering never fringes the edge with another.
pub(super) fn finish(samples: &[Option<Rgb>], size: usize, supersample: usize, outline: usize) -> Vec<[u8; 4]> {
    let side = size * supersample;
    let near = near_silhouette(samples, side, outline);
    let layered: Vec<[f32; 4]> = samples
        .iter()
        .zip(near)
        .map(|(sample, near)| match sample {
            Some(color) => [color[0] as f32, color[1] as f32, color[2] as f32, 1.0],
            None => [OUTLINE[0] as f32, OUTLINE[1] as f32, OUTLINE[2] as f32, if near { OUTLINE_ALPHA } else { 0.0 }],
        })
        .collect();
    (0..size * size).map(|at| average(&layered, side, supersample, [at % size, at / size])).collect()
}

/// The samples within `radius` of the silhouette's edge, where the outline shows around it.
fn near_silhouette(samples: &[Option<Rgb>], side: usize, radius: usize) -> Vec<bool> {
    let reach = radius as isize;
    let around = -reach..=reach;
    let disk: Vec<[isize; 2]> =
        around.clone().flat_map(|dy| around.clone().map(move |dx| [dx, dy])).filter(|[dx, dy]| dx * dx + dy * dy <= reach * reach).collect();
    let hit = |x: isize, y: isize| (0..side as isize).contains(&x) && (0..side as isize).contains(&y) && samples[y as usize * side + x as usize].is_some();
    let mut near = vec![false; side * side];
    for (x, y) in (0..side as isize).flat_map(|y| (0..side as isize).map(move |x| (x, y))) {
        let edge = hit(x, y) && [[1, 0], [-1, 0], [0, 1], [0, -1]].iter().any(|[dx, dy]| !hit(x + dx, y + dy));
        if edge {
            stamp(&mut near, side, [x, y], &disk);
        }
    }
    near
}

/// Marks the disk around `center`, inside the square.
fn stamp(near: &mut [bool], side: usize, [x, y]: [isize; 2], disk: &[[isize; 2]]) {
    for [dx, dy] in disk {
        let (column, row) = (x + dx, y + dy);
        if (0..side as isize).contains(&column) && (0..side as isize).contains(&row) {
            near[row as usize * side + column as usize] = true;
        }
    }
}

/// One pixel: its samples' colors weighted by their opacity, and their mean opacity.
fn average(layered: &[[f32; 4]], side: usize, supersample: usize, [x, y]: [usize; 2]) -> [u8; 4] {
    let mut sum = [0.0f32; 4];
    for row in y * supersample..(y + 1) * supersample {
        for [red, green, blue, alpha] in &layered[row * side + x * supersample..row * side + (x + 1) * supersample] {
            sum = [sum[0] + red * alpha, sum[1] + green * alpha, sum[2] + blue * alpha, sum[3] + alpha];
        }
    }
    let opacity = sum[3] / (supersample * supersample) as f32;
    if sum[3] == 0.0 {
        return [OUTLINE[0], OUTLINE[1], OUTLINE[2], 0];
    }
    [sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3], opacity * 255.0].map(|channel| channel.round().clamp(0.0, 255.0) as u8)
}

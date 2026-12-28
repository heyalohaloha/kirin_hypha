pub(super) fn missing_imd_axes(code: u32) -> Vec<[f64; 11]> {
    let hz = if code == 40 {
        &[6880., 6940., 7060., 7120.][..]
    } else {
        &[1000., 18000., 21000.][..]
    };
    hz.iter()
        .map(|&f| {
            let mut r = [0.; 11];
            r[0] = f;
            r
        })
        .collect()
}

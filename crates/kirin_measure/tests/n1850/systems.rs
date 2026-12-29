//! 答えの分かる系の一覧（遅延・EQ・全通過・2 つの道・研究の区間の積）。
use rustfft::num_complex::Complex;
use std::f64::consts::TAU;

pub type C = Complex<f64>;
pub type Response = Box<dyn Fn(f64) -> C>;

/// アナログ原型の区間（0 山谷、1 低棚、2 高棚）。
#[derive(Clone, Copy)]
pub struct Section(pub u8, pub f64, pub f64, pub f64, pub f64);

impl Section {
    fn at(self, hz: f64) -> C {
        let Section(kind, f0, q, db, power) = self;
        let s = C::new(0., hz / f0);
        let a = 10f64.powf(db / 40.);
        let h = match kind {
            0 => (s * s + s * (a / q) + 1.) / (s * s + s / (a * q) + 1.),
            1 => (s * s + s * (a.sqrt() / q) + a) / (s * s * a + s * (a.sqrt() / q) + 1.) * a,
            _ => (s * s * a + s * (a.sqrt() / q) + 1.) / (s * s + s * (a.sqrt() / q) + a) * a,
        };
        C::from_polar(h.norm().powf(power), h.arg() * power)
    }
}

pub fn delay(seconds: f64) -> impl Fn(f64) -> C {
    move |hz| C::from_polar(1., -TAU * hz * seconds)
}

pub fn eq(sections: Vec<Section>, gain_db: f64) -> impl Fn(f64) -> C {
    move |hz| {
        sections
            .iter()
            .fold(C::new(10f64.powf(gain_db / 20.), 0.), |h, s| h * s.at(hz))
    }
}

pub fn allpass(f0: f64, q: f64) -> impl Fn(f64) -> C {
    move |hz| {
        let s = C::new(0., hz / f0);
        (s * s - s / q + 1.) / (s * s + s / q + 1.)
    }
}

/// 一定の道に `g` 倍の道を `d` 秒後に足す。
pub fn two_paths(g: f64, d: f64) -> impl Fn(f64) -> C {
    move |hz| C::new(1., 0.) + delay(d)(hz) * g
}

pub struct System {
    pub name: String,
    /// 定義の遅延（秒）。None は定義できない。
    pub tau: Option<f64>,
    /// 最初に音が届く時刻（秒）。
    pub first: f64,
    /// 両方の秒に足す固定の標本数（fs によらず同じ）。
    pub base: f64,
    pub h: Response,
}

pub const BASE: f64 = 100.;

fn system(name: impl Into<String>, tau: Option<f64>, first: f64, h: Response) -> System {
    System {
        name: name.into(),
        tau,
        first,
        base: BASE,
        h,
    }
}

fn sections(path: &str, name: &str) -> (Vec<Section>, f64) {
    let text = std::fs::read_to_string(path).unwrap();
    let mut out = Vec::new();
    let mut gain = 0.;
    for line in text.lines().filter(|l| l.starts_with(name)) {
        // 2 列目の説明には引用符の中にコンマがある。後ろから読む。
        let c: Vec<&str> = line.rsplitn(7, ',').collect();
        let n = |i: usize| c[i].trim().parse::<f64>().unwrap();
        out.push(Section(n(5) as u8, n(4), n(3), n(2), n(1)));
        gain = n(0);
    }
    assert!(!out.is_empty(), "{name}");
    (out, gain)
}

pub fn systems(fs: f64) -> Vec<System> {
    let us = 1.0e-6;
    let mut out = Vec::new();
    for samples in [0., 0.5, 1., 64.3] {
        let t = samples / fs;
        let mut s = system(
            format!("ctl_delay_{samples}"),
            Some(t),
            t,
            Box::new(delay(t)),
        );
        s.base = 0.;
        out.push(s);
    }
    let peak = |f0, q, db| Section(0, f0, q, db, 1.);
    for (name, sec) in [
        ("ctl_eq_peak1k_+6", peak(1_000., 1., 6.)),
        ("ctl_eq_peak400_+12", peak(400., 2., 12.)),
        ("ctl_eq_lowshelf100_+12", Section(1, 100., 0.707, 12., 1.)),
        (
            "ctl_eq_highshelf8k_-12",
            Section(2, 8_000., 0.707, -12., 1.),
        ),
        ("ctl_eq_highshelf4k_+12", Section(2, 4_000., 0.707, 12., 1.)),
    ] {
        out.push(system(name, Some(0.), 0., Box::new(eq(vec![sec], 0.))));
        // With nothing ahead of it: the peak may then lie before the pilot.
        let mut bare = system(
            format!("{name}_base0"),
            Some(0.),
            0.,
            Box::new(eq(vec![sec], 0.)),
        );
        bare.base = 0.;
        out.push(bare);
        let t = 64.3 / fs;
        let e = eq(vec![sec], 0.);
        out.push(system(
            format!("{name}_delay64.3"),
            Some(t),
            t,
            Box::new(move |f| e(f) * delay(t)(f)),
        ));
    }
    let mix = [
        peak(100., 1., 3.),
        peak(400., 2., -4.),
        peak(1_000., 1., 2.),
        peak(3_000., 1.4, -3.),
        Section(2, 8_000., 0.707, 4., 1.),
    ];
    for count in [3, 5] {
        out.push(system(
            format!("ctl_eq_{count}sections"),
            Some(0.),
            0.,
            Box::new(eq(mix[..count].to_vec(), 0.)),
        ));
    }
    // 位相が直線の EQ：大きさだけを変え、足した遅延は固定の標本数だけ。
    for (name, sec) in [
        ("linphase_peak1k_+6", peak(1_000., 1., 6.)),
        (
            "linphase_highshelf8k_-12",
            Section(2, 8_000., 0.707, -12., 1.),
        ),
    ] {
        let e = eq(vec![sec], 0.);
        out.push(system(
            name,
            Some(0.),
            0.,
            Box::new(move |f| C::new(e(f).norm(), 0.)),
        ));
    }
    for f0 in [200., 1_000., 5_000.] {
        out.push(system(
            format!("ctl_allpass2_{f0}"),
            Some(0.),
            0.,
            Box::new(allpass(f0, 0.707)),
        ));
    }
    for g in [
        0.3, 0.5, 0.7, 0.85, 0.9, 0.95, 1.0, 1.07, 1.2, 1.4, 2.0, 3.0, 10.0,
    ] {
        for d in [20. * us, 50. * us, 100. * us, 500. * us] {
            let tau = match g {
                g if g < 1. => Some(0.),
                g if g > 1. => Some(d),
                _ => None,
            };
            let name = format!("two_g{g}_d{:.0}us", d / us);
            out.push(system(name, tau, 0., Box::new(two_paths(g, d))));
        }
    }
    for (g, d) in [(-0.9_f64, 50. * us), (10., 5_000. * us)] {
        let tau = if g.abs() < 1. { 0. } else { d };
        let name = format!("two_g{g}_d{:.0}us", d / us);
        out.push(system(name, Some(tau), 0., Box::new(two_paths(g, d))));
    }
    out.push(system(
        "ctl_delay_150us",
        Some(150. * us),
        150. * us,
        Box::new(delay(150. * us)),
    ));
    if let Ok(path) = std::env::var("KIRIN_C1_SECTIONS") {
        for (name, added) in [
            ("EQ_a", 5.3 * us),
            ("EQ_b", -5.3 * us),
            ("CE_g0.7", 20.588235 * us),
            ("CE_g1.2", 27.272727 * us),
        ] {
            let (secs, gain) = sections(&path, name);
            let e = eq(secs, gain);
            out.push(system(
                format!("eqdelay_{name}"),
                Some(added),
                added,
                Box::new(move |f| e(f) * delay(added)(f)),
            ));
        }
    }
    out
}

/// 係数の読み方を、研究の 31 点の値と照らす。
pub fn check_sections(path: &str, values: &str) {
    let text = std::fs::read_to_string(values).unwrap();
    for (name, added) in [("CE_g0.7", 20.588235e-6), ("CE_g1.2", 27.272727e-6)] {
        let (secs, gain) = sections(path, name);
        let e = eq(secs, gain);
        let (mut db, mut deg) = (0_f64, 0_f64);
        for line in text.lines().filter(|l| l.starts_with(name)) {
            let c: Vec<f64> = line
                .split(',')
                .skip(1)
                .map(|v| v.parse().unwrap())
                .collect();
            let hz = 20. * 10f64.powf((c[0] - 1.) / 10.);
            let h = e(hz) * delay(added)(hz);
            db = db.max((20. * h.norm().log10() - c[4]).abs());
            let diff = h.arg().to_degrees() - c[5];
            deg = deg.max((diff - 360. * (diff / 360.).round()).abs());
        }
        println!("CHECK\t{name}\tmax_db={db:.5}\tmax_deg={deg:.5}");
        assert!(db < 0.01 && deg < 0.1, "{name} {db} {deg}");
    }
}

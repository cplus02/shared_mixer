use std::ffi::c_void;
use std::io::{self, Write};

#[repr(C)]
struct Settings {
    version: u32,
    eq_db: [f32; 10],
    reverb_mix: f32,
    width: f32,
    master_gain: f32,
    crossfeed: u32,
}

type Mixer = *mut c_void;
extern "C" {
    fn sm_create(
        api: u32,
        hz: u32,
        max: u32,
        bypass: u32,
        s: *const Settings,
        out: *mut Mixer,
    ) -> i32;
    fn sm_destroy(m: Mixer);
    fn sm_delay_frames(m: *const c_void) -> u32;
    fn sm_max_tail_frames(m: *const c_void) -> u32;
    fn sm_set_settings(m: Mixer, s: *const Settings) -> i32;
    fn sm_reset(m: Mixer) -> i32;
    fn sm_process_planar(m: Mixer, l: *mut f32, r: *mut f32, n: u32) -> i32;
    fn sm_process_interleaved(m: Mixer, lr: *mut f32, n: u32) -> i32;
    fn sm_drain_planar(m: Mixer, l: *mut f32, r: *mut f32, n: u32, w: *mut u32, d: *mut u32)
        -> i32;
    fn sm_drain_interleaved(m: Mixer, lr: *mut f32, n: u32, w: *mut u32, d: *mut u32) -> i32;
}

const INITIAL: Settings = Settings {
    version: 1,
    eq_db: [3., -2., 1., -4., 5., -3., 2., -1., 4., -5.],
    reverb_mix: 0.375,
    width: 1.5,
    master_gain: 1.25,
    crossfeed: 1,
};
const CHANGED: Settings = Settings {
    version: 1,
    eq_db: [-1., 4., -3., 2., -5., 1., -4., 3., -2., 5.],
    reverb_mix: 0.125,
    width: 0.75,
    master_gain: 0.625,
    crossfeed: 0,
};

// Caller owns the live handle exclusively; both buffers cover every requested frame.
unsafe fn render(m: Mixer, planar: bool, block: usize, interrupt: bool) -> Vec<u32> {
    let delay = sm_delay_frames(m) as usize;
    let tail = sm_max_tail_frames(m) as usize;
    assert!(tail <= 192000);
    let mut bits = vec![delay as u32, tail as u32];
    let mut a = vec![0.; 2 * block];
    let mut b = vec![0.; block];
    let mut frame = 0;
    let mut drained = 0;
    let mut finished = false;
    loop {
        let n;
        if let Some(end) = [5011, 16217, 16391].into_iter().find(|&e| frame < e) {
            if frame == 5011 {
                assert_eq!(sm_set_settings(m, &CHANGED), 0);
            }
            if frame == 16217 {
                assert_eq!(sm_set_settings(m, &INITIAL), 0);
            }
            n = block.min(end - frame);
            for i in 0..n {
                let t = (frame + i) as i32;
                let l = ((t * 73) % 1024 - 512) as f32 / 256.;
                let r = ((t * 137 + 31) % 2048 - 1024) as f32 / 1024.;
                if planar {
                    a[i] = l;
                    b[i] = r;
                } else {
                    a[2 * i] = l;
                    a[2 * i + 1] = r;
                }
            }
            let status = if planar {
                sm_process_planar(m, a.as_mut_ptr(), b.as_mut_ptr(), n as u32)
            } else {
                sm_process_interleaved(m, a.as_mut_ptr(), n as u32)
            };
            assert_eq!(status, 0);
            frame += n;
        } else {
            let cap = if interrupt { 1 } else { block as u32 };
            let (mut w, mut d) = (u32::MAX, u32::MAX);
            let status = if planar {
                sm_drain_planar(m, a.as_mut_ptr(), b.as_mut_ptr(), cap, &mut w, &mut d)
            } else {
                sm_drain_interleaved(m, a.as_mut_ptr(), cap, &mut w, &mut d)
            };
            assert_eq!(status, 0);
            assert!(w <= cap && d <= 1 && (d == 1 || w == cap));
            n = w as usize;
            for i in n..cap as usize {
                let pair = if planar {
                    (a[i], b[i])
                } else {
                    (a[2 * i], a[2 * i + 1])
                };
                assert_eq!(pair, (0., 0.));
            }
            if finished {
                assert_eq!((w, d), (0, 1));
                break;
            }
            drained += n;
            assert!(drained <= delay + tail);
            finished = d == 1;
        }
        for i in 0..n {
            let (l, r) = if planar {
                (a[i], b[i])
            } else {
                (a[2 * i], a[2 * i + 1])
            };
            assert!(l.abs() <= 1. && r.abs() <= 1.);
            bits.extend([l.to_bits(), r.to_bits()]);
        }
        if interrupt && (drained > 0 || finished) {
            return bits;
        }
    }
    assert!(drained >= delay && bits[2..].iter().any(|x| x & 0x7fffffff != 0));
    bits
}

fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args().collect();
    let planar = args[1] == "planar";
    let block = args[2].parse().unwrap();
    let mut m = std::ptr::null_mut();
    let fresh = unsafe {
        assert_eq!(sm_create(1, 48000, 4096, 0, &INITIAL, &mut m), 0);
        assert!(!m.is_null());
        let fresh = render(m, planar, block, false);
        assert_eq!(sm_reset(m), 0);
        assert!(fresh.starts_with(&render(m, planar, block, true)));
        assert_eq!(sm_reset(m), 0);
        assert!(fresh == render(m, planar, block, false));
        sm_destroy(m);
        fresh
    };
    let mut out = io::BufWriter::new(io::stdout().lock());
    for word in fresh {
        out.write_all(&word.to_ne_bytes())?;
    }
    out.flush()
}

# Offline SIGFM benchmark

Reproducible offline evaluation of the native SIGFM matcher (the no-wine default
of the `goodixgm168sigfm` driver) on recorded raw frames. It runs the exact
driver code — route-B preprocessing + the SIFT/SIGFM matcher + the gallery
engine, extracted straight out of `../0002-goodixgm168sigfm-matching-driver.patch`
— so a number here is the number the live driver would produce at the same
tolerances. Use it to pick the operating point in `extras/fprintd-tuning.conf`
and to A/B the matcher against the vendor engine ground truth.

## What it needs

- OpenCV 4 with the SIFT feature (`opencv4`: core, imgproc, features2d).
- GNU make ≥ 4.3.
- A dark/background frame and one or more session directories, each with
  `enroll/`, `genuine/`, `impostor/` of `*-raw.bin` files (80×64 little-endian
  u16, engine orientation — the harness transposes to the driver's 64×80, same
  as `goodix_gm168_decode_frame`). These recordings are **not** in the repo; they
  carry a real person's fingerprints and stay local.

## Build and run

```sh
cd hwtest
make
./sigfm_bench <bg.bin> <session_dir> [<session_dir> ...]
# or: make run BG=<bg.bin> SESS="s1 s2 s3"
```

`make` extracts the driver sources into `src/` (git-ignored) and builds
`sigfm_bench`. Output is per-session and total genuine/impostor accept counts
plus the score min/median/max, so you can read the accept threshold straight off
the impostor ceiling.

## Env knobs (no recompile — the matcher reads them at runtime)

| var | default | meaning |
|-----|---------|---------|
| `TVERIFY` | 60 | accept threshold on the SIGFM score |
| `SIGFM_DIST` / `SIGFM_LEN` / `SIGFM_ANG` / `SIGFM_MINMATCH` | 0.75 / 0.05 / 0.05 / 5 | matcher tolerances |
| `GAP_S` | 0.7 | touch-split gap in seconds (same grouping as matchd replay) |
| `ENROLL_CAP` | 12 | max enroll touches kept in the gallery |
| `LEARN` | 0 | 1 = adaptive-append each genuine accept (models the driver's in-use learning) |
| `TADAPT` | 100 | learn threshold when `LEARN=1` (clamped to ≥ `TVERIFY`, as in the driver) |
| `ADAPT_MAX` | 48 | learned-template ring size when `LEARN=1` (newest overwrites oldest, as in the driver) |
| `DENSE` | 0 | 1 = put every enroll frame in the gallery (vs one representative per touch) |
| `TRANSPOSE` | 1 | transpose recorded 80×64 frames to the driver's 64×80 |
| `VERBOSE` | 0 | print every touch's score |

## Results on the one-operator dataset (3 sessions, 71 genuine / 69 impostor touches)

Driver-like gallery (one representative per enroll touch, adaptive learning on:
`DENSE=0 LEARN=1`), maximum genuine accepts at **zero** impostor accepts:

| tolerances | TVERIFY | genuine | impostor |
|------------|---------|---------|----------|
| 0.85/0.10/0.10 (old default) | 1000 | 10/71 | 0/69 |
| 0.80/0.08/0.08 (shipped) | 200 | ~15/71 | 0/69 |
| 0.80/0.08/0.08 | 150 | 17/71 | 0/69 (impostor ceiling 139) |

Keeping every enroll frame (`DENSE=1 LEARN=1`) lifts 0.80/0.08/0.08 to ~25/71 at
zero impostor, at the cost of a larger template.

**Honest read of these numbers.** Native SIGFM is a weak fallback, not vendor
parity. The vendor engine (`gm168-matchd`, Milan algorithm) scores 67/71 at 0/69
on this same data and ~30/30 live; native SIGFM clears only ~15–25/71 before
impostor scores start to overlap. The retune (0.80/0.08/0.08, TVERIFY=200) is a
strict, safe improvement over the previous point — more genuine accepts at the
same zero false-accept rate once frames are correctly oriented — but the vendor
engine remains the recommended path for daily use. Reaching parity without wine
is the native-port project tracked separately.

The dataset is a single operator and a handful of impostor fingers, so the
margin above the impostor ceiling is small; a broader population may need a
higher `TVERIFY`.

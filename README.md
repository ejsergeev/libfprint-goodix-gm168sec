# libfprint-goodix-gm168sec

[![build](https://github.com/ejsergeev/libfprint-goodix-gm168sec/actions/workflows/build.yml/badge.svg)](https://github.com/ejsergeev/libfprint-goodix-gm168sec/actions/workflows/build.yml)
[![License: LGPL v2.1](https://img.shields.io/badge/License-LGPL_v2.1-blue.svg)](LICENSE)

A build of [libfprint](https://gitlab.freedesktop.org/libfprint/libfprint)
with support for the **Goodix GM168SEC** fingerprint reader (USB `27c6:589a`),
which stock libfprint lists as unsupported.

The sensor is a ~13 mm² touch reader whose frames are far too small for
libfprint's built-in NBIS/Bozorth minutiae matcher. This package adds two
drivers:

- **`goodixgm168`** — USB transport, TLS-PSK session, sensor init and capture.
  Used for the one-time pre-shared-key provisioning bootstrap.
- **`goodixgm168sigfm`** — the matching driver. It runs a **host-side SIFT
  matcher (SIGFM)** on the captured frames, with quality-gated enrollment, an
  **adaptive gallery** that learns your placements over time, early-exit
  verification, and an env-tunable operating point. It binds the device by
  default.

Optionally, matching can be handed to the sensor vendor's own engine — the one
Windows Hello uses — running out of process under Wine with a DLL you copy
from your own Windows installation (it is not shipped here). See
[`matchd/README.md`](matchd/README.md).

It is a drop-in replacement for the system `libfprint`: same soname, same
exported symbols, same installed files, plus the two drivers.

> **Status — honest version.** This works on real hardware for day-to-day
> login, but it is a small, finicky sensor. Recognition is finger- and
> placement-dependent; you must enrol a well-contacting finger and the
> adaptive gallery needs a few sittings to converge. The security margins here
> were measured on a **single-operator dataset** — treat the false-accept
> figures as indicative, not guaranteed. See [Operating point](#operating-point)
> and [How it works](#how-it-works).

---

## Requirements

- Arch Linux (or derivative), `x86_64` — or Debian/Ubuntu 24.04+ via the
  `.deb` (see [On Debian / Ubuntu](#on-debian--ubuntu-deb)).
- The Goodix GM168SEC sensor, USB ID `27c6:589a` (`lsusb | grep 27c6:589a`).
- **The sensor's 32-byte pre-shared key**, extracted once from the Windows
  installation that provisioned the reader. **The driver does nothing without
  it** — see [Pre-shared key](#pre-shared-key-required). This is the hard
  prerequisite; budget time for it.

## Install

### From this repository

Works today, no AUR account needed:

```bash
git clone https://github.com/ejsergeev/libfprint-goodix-gm168sec.git
cd libfprint-goodix-gm168sec
makepkg -si
```

### From the AUR

```bash
# with an AUR helper
paru -S libfprint-goodix-gm168sec      # or: yay -S ...

# or manually
git clone https://aur.archlinux.org/libfprint-goodix-gm168sec.git
cd libfprint-goodix-gm168sec
makepkg -si
```

The build fetches the signed upstream libfprint `v1.94.100` tag and applies the
two patches in this repo. If makepkg stops on the upstream tag signature,
import the libfprint release key once:

```bash
gpg --recv-keys D4C501DA48EB797A081750939449C2F50996635F
```

Because this package `replaces`/`conflicts` `libfprint`, pacman will ask to
remove the stock `libfprint` — that is expected; this package provides it.

### Keep it across system upgrades

This provides `libfprint`, so a normal `pacman -Syu` will **not** pull the
stock package back (different package name). You only rebuild when you want a
newer libfprint base: bump `pkgver` once the patches are refreshed against it.
If you ever see a dependency want to pull stock `libfprint`, it means something
requires a newer version than `pkgver`; rebuild this against that version.

### On Debian / Ubuntu (.deb)

Ubuntu **24.04 or newer** (its apt `meson` is ≥ 0.62, required by libfprint
1.94.100, and OpenCV ≥ 4.4 has SIFT in the main `features2d` module). The same
driver source builds against OpenCV 4 or 5. On 22.04 the build works only with
a newer meson than the apt default (e.g. `pipx install meson`).

```bash
git clone https://github.com/ejsergeev/libfprint-goodix-gm168sec.git
cd libfprint-goodix-gm168sec

# build dependencies
sudo apt-get update
sudo apt-get install -y build-essential devscripts debhelper meson ninja-build \
  pkg-config git libglib2.0-dev libgusb-dev libgudev-1.0-dev libssl-dev \
  libpixman-1-dev libopencv-dev libcairo2-dev libgirepository1.0-dev \
  gobject-introspection python3

# build the .deb
./build-deb.sh

# install it (replaces the stock libfprint-2-2 in place)
sudo apt-get install ./libfprint-goodix-gm168sec_*.deb
```

The package **Provides/Conflicts/Replaces** `libfprint-2-2`, `libfprint-2-dev`
and `gir1.2-fprint-2.0`, so `fprintd` and every other consumer keep working —
the drivers are compiled into `libfprint-2.so.2`, whose soname and exported
symbols are identical to upstream 1.94.100. `apt` will remove the stock
libfprint packages and install this one; that is expected.

A normal `apt upgrade` can later pull the stock `libfprint-2-2` back (same
provided name, higher archive version). To prevent that, pin it:

```bash
sudo tee /etc/apt/preferences.d/libfprint-goodix-gm168sec >/dev/null <<'EOF'
Package: libfprint-2-2 libfprint-2-dev gir1.2-fprint-2.0
Pin: release *
Pin-Priority: -1
EOF
```

Then continue with the pre-shared key and enrolment steps below (they are
OS-independent). The `.deb` is built and **test-installed on Ubuntu 24.04 in CI** (`.github/workflows/build-deb.yml`).

## Pre-shared key (required)

Everything past the initial handshake runs inside a TLS-PSK session. The key is
**32 bytes, unique to each sensor**, created when Windows first provisioned the
reader, and stored **sealed** in the sensor (encrypted with the Windows Data
Protection API). It is never on the sensor or host in plaintext.

The driver expects it at:

```
/etc/goodix-gm168/psk.bin      # 32 bytes, mode 0600, root:root
```

(Override the directory with `FP_GOODIX_GM168_DIR` for unprivileged testing.)

### Recovering it, once

1. **Read the sealed blob** off the sensor on Linux. On first run with no
   `psk.bin`, the driver reads the 324-byte sealed blob using command `0xe4`
   and writes it to `/etc/goodix-gm168/sealed.bin`, then fails with a message
   pointing at it. This step only *reads* from the device. Run it from a short
   root program using the public API (fprintd's `ProtectSystem=strict` cannot
   write `/etc`), e.g. via the `goodixgm168` driver with
   `FP_DRIVERS_ALLOWLIST=goodixgm168`.
2. **Decrypt it on Windows.** DPAPI master keys are bound to the Windows
   install that provisioned the sensor, so the blob must be unsealed there
   (a task running as `SYSTEM` can load the service account's master keys).
   The result is the 32-byte key.
3. **Install it:** `sudo install -Dm600 psk.bin /etc/goodix-gm168/psk.bin`.

> Reinstalling Windows or moving the sensor to another machine regenerates the
> master keys and makes the blob undecryptable — the sensor must be
> re-provisioned from Windows and the key extracted again. **Back up
> `psk.bin`.** It is a device credential: anything that can read it can talk to
> the sensor.

## Enrol a finger

```bash
sudo systemctl stop fprintd     # release the device if the daemon holds it
fprintd-enroll -f right-index-finger
```

Technique matters on a sensor this small:

- Pick **one** natural placement — the way you will actually touch it at login
  — and repeat it for all requested presses. Same spot on the pad, flat
  contact, moderate pressure. **Do not** "move the finger around."
- **Press and hold** briefly each time; don't tap-and-lift (the landing
  instant produces junk frames).
- If enrolment is refused ("N of 14 presses agree, K needed"), the finger
  wasn't repeatable enough that round — try again, or a different finger.

Verify it took:

```bash
fprintd-verify        # repeat a few times
```

The adaptive gallery learns each confident match, so recognition improves over
the first sittings. A quick way to seed it is to run `fprintd-verify` a dozen
times in your habitual posture right after enrolling.

## Operating point

The matcher tolerances and thresholds live in **fprintd's environment**, so you
can tune them without rebuilding. The recommended point (looser geometric
tolerance to absorb cross-session skin deformation, threshold scaled to match)
ships in [`extras/fprintd-tuning.conf`](extras/fprintd-tuning.conf):

```bash
sudo install -Dm644 extras/fprintd-tuning.conf \
  /etc/systemd/system/fprintd.service.d/50-gm168-tuning.conf
sudo systemctl daemon-reload
sudo systemctl restart fprintd
```

Removing that file reverts to the conservative built-in defaults
(`SIGFM 0.75/0.05/0.05`, `TVERIFY=60`). The tuned point trades some measured
false-accept margin for usability; the numbers behind it come from a
single-operator dataset, so choose deliberately.

## PAM (login / sudo / lock screen)

Once enrol and verify work, wire it into PAM. Fingerprint is added as
*sufficient*, so a match logs you in and any failure falls through to the
normal password prompt — you cannot lock yourself out.

```bash
# sudo
sudo sed -i '1i auth      sufficient pam_fprintd.so' /etc/pam.d/sudo

# lock screen: one PAM conversation serves many presses, so the reader is not
# re-initialised on every attempt
sudo tee /etc/pam.d/omarchy-lock-fingerprint >/dev/null <<'EOF'
#%PAM-1.0
auth       required   pam_fprintd.so max-tries=10 timeout=60
account    include    system-local-login
EOF
```

Test with a **root shell already open** as a safety line:

```bash
sudo -k; sudo true     # prompts for fingerprint, falls back to password
```

### Omarchy lock screen (optional)

Omarchy's lock plugin ignores the "scan failed" messages pam_fprintd sends and
blanks the screen after 5 s, so an in-progress scan can go dark with no
feedback. [`extras/omarchy-lock-Service.qml`](extras/omarchy-lock-Service.qml)
is a drop-in replacement that wakes the display and shows the failure text on
each rejected scan, and lengthens the blank timeout. Install it via omarchy's
own plugin-clone mechanism (never edit `/usr/share/omarchy`):

```bash
omarchy plugin clone omarchy.lock                       # creates ~/.config/omarchy/plugins/<user>.lock
cp extras/omarchy-lock-Service.qml \
   ~/.config/omarchy/plugins/*.lock/Service.qml         # saves hot-reload
```

## Uninstall / revert to stock

```bash
sudo pacman -S libfprint            # reinstall the official package
# remove the PAM lines you added and the tuning drop-in:
sudo sed -i '/pam_fprintd.so/d' /etc/pam.d/sudo
sudo rm -f /etc/systemd/system/fprintd.service.d/50-gm168-tuning.conf
sudo systemctl daemon-reload
```

Biometric data lives in `/var/lib/fprint/` (templates) and, for this driver,
`/var/lib/fprint/goodix-gm168-*.bin` (cached dark reference and the learned
adaptive gallery). Delete those to reset enrolment/learning.

## How it works

- Frames (80×64, 500 dpi) are captured over the TLS-PSK session and
  preprocessed ("route-B": background subtraction + envelope normalisation).
- **SIGFM** extracts SIFT keypoints and scores a probe against the enrolled
  gallery by descriptor match + geometric consistency. SIFT is
  translation/rotation invariant, which is what makes independent presses on a
  tiny sensor matchable at all — where the minutiae matcher scores zero.
- **Enrollment** keeps every press that has features and gates the finger on a
  self-consistent cluster.
- **Adaptive gallery**: a confident verify (well above the impostor ceiling)
  appends that placement to a rolling per-enrollment sidecar
  (`/var/lib/fprint/goodix-gm168-adapt.bin`), so coverage of your real
  placements grows with use. Re-enrolling or deleting the file resets it.
- **Calibration** rejects dark frames contaminated by a resting finger and
  caches a clean dark reference for fast, robust startup.

Full development history and measurements are in the project's research notes.

## Security notes

- False-accept margins were measured on a **single operator**. This is a
  convenience unlock, not a hardened security boundary; keep a password path
  (the PAM setup above does).
- The pre-shared key is a device credential — protect `psk.bin`.
- The adaptive gallery only learns from matches already above the accept
  threshold, so a learned template cannot be one an impostor could have
  produced; still, deleting the sidecar resets it if you want a clean slate.

## Credits & license

- [libfprint](https://gitlab.freedesktop.org/libfprint/libfprint) — LGPL-2.1+.
- SIGFM SIFT matcher, vendored from
  [goodix-fp-linux-dev](https://github.com/goodix-fp-linux-dev) — LGPL-2.1+.
- Goodix GM168SEC transport/protocol reverse-engineering builds on the
  out-of-tree `goodix-gm168` project.

This package and its patches are released under **LGPL-2.1-or-later**, matching
libfprint. See [`LICENSE`](LICENSE).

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
[step 4 of the quick start](#4-optional-the-same-matcher-as-windows-hello).

It is a drop-in replacement for the system `libfprint`: same soname, same
exported symbols, same installed files, plus the two drivers.

> **Status — honest version.** This works on real hardware for day-to-day
> login, but it is a small, finicky sensor. Recognition is finger- and
> placement-dependent; you must enrol a well-contacting finger and the
> adaptive gallery needs a few sittings to converge. The security margins here
> were measured on a **single-operator dataset** — treat the false-accept
> figures as indicative, not guaranteed. See [Operating point](#operating-point)
> and [How it works](#how-it-works). The optional vendor engine is far more
> forgiving, but has only been measured on one sensor.

---

## What you need

- The sensor: `lsusb | grep 27c6:589a` prints a line.
- Ubuntu 24.04+ / Debian (`.deb`) or Arch Linux, `x86_64`.
- **Access, once, to the Windows installation that set the reader up.** The
  sensor only talks over an encrypted session whose key Windows created and
  sealed inside the sensor; only that Windows can unseal it. After the key is
  recovered Linux no longer needs Windows. There is no way around this step
  short of overwriting the key in the sensor, which this project does not do
  (it would break Windows Hello and has not been shown to be reversible).

## Quick start

Four steps. Steps 1–3 are required, step 4 is optional.

### 1. Install the package

**Ubuntu / Debian** — download the `.deb` from the
[Releases](https://github.com/ejsergeev/libfprint-goodix-gm168sec/releases)
page, then:

```bash
sudo apt-get install ./libfprint-goodix-gm168sec_*.deb fprintd
```

**Arch Linux:**

```bash
paru -S libfprint-goodix-gm168sec fprintd      # or: yay -S ...
```

The package replaces the stock `libfprint`; apt/pacman will say so, that is
expected. To build it yourself instead, see [Building from source](#building-from-source).

### 2. Recover the sensor key (once, needs Windows)

1. **Linux:** read the sealed key out of the sensor. This only reads.

   ```bash
   sudo gm168-read-sealed          # Arch: sudo extras/gm168-read-sealed from a clone
   ```

   It writes `sealed.bin` (324 bytes) into the current directory.
2. Copy `sealed.bin` and [`extras/unseal-psk.ps1`](extras/unseal-psk.ps1) into
   one folder on Windows.
3. **Windows:** open PowerShell **as administrator** in that folder and run:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\unseal-psk.ps1 .\sealed.bin
   ```

   It writes `psk.bin` (32 bytes) next to `sealed.bin`.
4. **Linux:** install the key.

   ```bash
   sudo install -Dm600 psk.bin /etc/goodix-gm168/psk.bin
   ```

5. Keep a private backup of `psk.bin` and delete the copy on the Windows disk.

Details and caveats: [About the pre-shared key](#about-the-pre-shared-key).

### 3. Enrol and test

```bash
fprintd-enroll          # touch the sensor until it says enroll-completed
fprintd-verify          # touch once: verify-match
```

Check with another finger too: it must say `verify-no-match`.

`gm168-setup status` (Ubuntu/Debian package; `extras/gm168-setup` elsewhere)
shows what is in place and what is missing.

### 4. Optional: the same matcher as Windows Hello

> **No-Wine alternative.** If you would rather not run Wine or the vendor DLL, the open
> clean-room matcher [`gm168sec-open-matcher`](https://github.com/ejsergeev/gm168sec-open-matcher)
> is a native engine that speaks the same protocol. Run it through the relay in native mode
> (`gm168-matchd --native --engine <binary>`, see [`matchd/README.md`](matchd/README.md#native-engine-no-wine)).
> The rest of this section is the vendor-engine (Wine) path.

Out of the box matching is done by the built-in SIFT matcher (SIGFM), which
is usable but placement-sensitive. The driver can instead use the sensor
vendor's own engine — the one Windows Hello uses — under Wine. You need the
engine DLL from your own Windows (it is not, and must not be, shipped here):

```
C:\Windows\System32\DriverStore\FileRepository\wbdiusb.inf_amd64_*\GoodixEngineAdapter.dll
```

On Ubuntu / Debian, from a clone of this repository:

```bash
sudo apt-get install wine64 gcc-mingw-w64-x86-64 make gcc
cd matchd
make
sudo make install
sudo make install-dll DLL=/path/to/GoodixEngineAdapter.dll
sudo make enable
sudo systemctl restart fprintd
```

Then enrol again, moving the finger slightly between touches (12 touches):

```bash
fprintd-delete $USER
fprintd-enroll
fprintd-verify
```

Measured live on one sensor, one series: 30 of 30 genuine touches accepted,
0 of 30 touches of another finger. Details: [`matchd/README.md`](matchd/README.md).

### Use it for sudo / login

Only after step 3 works:

```bash
sudo gm168-setup pam-enable      # undo: sudo gm168-setup pam-disable
```

Fingerprint is added as *sufficient*: a match authenticates, anything else
falls through to the password prompt. Test in a new terminal before closing
the current one: `sudo -k; sudo true`. Manual setup and the lock screen are in
[PAM](#pam-login--sudo--lock-screen).

## Under WSL2

The sensor has to be handed from Windows to WSL with
[usbipd-win](https://github.com/dorssel/usbipd-win), and Windows must close
its own session with the sensor first — otherwise the Linux handshake fails
("stuck TLS session"). In an administrator PowerShell (`usbipd list` shows the
bus id, here `2-7`):

```powershell
Set-Service WbioSrvc -StartupType Automatic; Start-Service WbioSrvc
# lock the screen (Win+L) and unlock with the finger once
Stop-Service WbioSrvc -Force
usbipd bind --busid 2-7 --force
usbipd attach --wsl --busid 2-7
```

While the sensor is attached to WSL, Windows Hello fingerprint login does not
work. To give it back:

```powershell
usbipd detach --busid 2-7
usbipd unbind --busid 2-7
Start-Service WbioSrvc
```

WSL has no local login session, so fprintd refuses an ordinary user
(`PermissionDenied`). Use `sudo` and name the user:

```bash
sudo fprintd-enroll $USER
sudo fprintd-verify $USER
```

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `lsusb` shows no `27c6:589a` | Sensor not present, or under WSL not attached — see [Under WSL2](#under-wsl2). |
| Enrol fails at once, the journal mentions `psk.bin` | The key is missing or not 32 bytes — redo [step 2](#2-recover-the-sensor-key-once-needs-windows). |
| `stuck TLS session` / `bad record mac` | Another OS left its session open. Dual boot: shut Windows down fully (not hibernate / Fast Startup). WSL: redo the hand-over above. A warm reboot of the same OS is handled automatically since 1.94.100-6 (journal: `sensor reports a power loss`). |
| `PermissionDenied: … device.enroll` | No local session (WSL, SSH): use `sudo fprintd-enroll $USER`. |
| `unseal-psk.ps1` says the blob cannot be unsealed | This is not the Windows installation that set the reader up, or Windows was reinstalled since. Set the fingerprint up in that Windows again, then repeat step 2 from the start. |
| A print enrolled with the vendor engine stops verifying | `gm168-matchd` is not running: `systemctl status gm168-matchd.socket gm168-matchd.service`. |
| Genuine finger often rejected (SIGFM) | Re-enrol with one repeatable placement, see [Enrolment technique](#enrolment-technique-sigfm), or use [step 4](#4-optional-the-same-matcher-as-windows-hello). |

For anything else, attach this to a bug report:

```bash
sudo journalctl -u fprintd -u gm168-matchd -n 100 --no-pager
```

## Building from source

### Arch

```bash
git clone https://github.com/ejsergeev/libfprint-goodix-gm168sec.git
cd libfprint-goodix-gm168sec
makepkg -si
```

The build fetches the signed upstream libfprint `v1.94.100` tag and applies the
two patches in this repo. If makepkg stops on the upstream tag signature,
import the libfprint release key once:

```bash
gpg --recv-keys D4C501DA48EB797A081750939449C2F50996635F
```

This package `provides` `libfprint`, so a normal `pacman -Syu` will not pull
the stock package back.

### Ubuntu / Debian

Ubuntu **24.04 or newer** (libfprint 1.94.100 needs meson ≥ 0.62, the matcher
needs OpenCV ≥ 4.4).

```bash
git clone https://github.com/ejsergeev/libfprint-goodix-gm168sec.git
cd libfprint-goodix-gm168sec

sudo apt-get update
sudo apt-get install -y build-essential devscripts debhelper meson ninja-build \
  pkg-config git libglib2.0-dev libgusb-dev libgudev-1.0-dev libudev-dev \
  systemd-dev libssl-dev libpixman-1-dev libopencv-dev libcairo2-dev \
  libgirepository1.0-dev gobject-introspection python3

./build-deb.sh
sudo apt-get install ./libfprint-goodix-gm168sec_*.deb
```

The package **Provides/Conflicts/Replaces** `libfprint-2-2`, `libfprint-2-dev`
and `gir1.2-fprint-2.0`, so `fprintd` and every other consumer keep working.
On install it also activates the tuned operating point as an fprintd drop-in
and pins the stock `libfprint-2-2` so an `apt upgrade` does not bring it back;
`apt purge` removes both. The `.deb` is built and test-installed on Ubuntu
24.04 in CI.

## About the pre-shared key

Everything past the initial handshake runs inside a TLS-PSK session. The key is
**32 bytes, unique to each sensor**, created when Windows first provisioned the
reader, and stored **sealed** in the sensor (encrypted with the Windows Data
Protection API under the account the driver service runs as). The driver
expects the unsealed key at:

```
/etc/goodix-gm168/psk.bin      # 32 bytes, mode 0600, root:root
```

(Override the directory with `FP_GOODIX_GM168_DIR` for unprivileged testing.)

- `gm168-read-sealed` asks the sensor for the 324-byte sealed blob (command
  `0xe4`, before any session). Nothing is written to the sensor.
- `unseal-psk.ps1` unseals it with DPAPI. The master keys belong to the
  `SYSTEM` account of that Windows installation, so the script runs itself
  once as `SYSTEM` through a one-shot scheduled task and removes the task.
- Reinstalling Windows or moving the sensor to another machine makes the blob
  undecryptable: the reader must be set up in Windows again and the key
  recovered again. **Back up `psk.bin`.**
- The key is a device credential: anything that can read it can talk to the
  sensor.

## Enrolment technique (SIGFM)

This applies to the built-in matcher. With the vendor engine (step 4) do the
opposite: shift the finger a little on every touch.

- Pick **one** natural placement — the way you will actually touch it at login
  — and repeat it for all requested presses. Same spot on the pad, flat
  contact, moderate pressure. **Do not** "move the finger around."
- **Press and hold** briefly each time; don't tap-and-lift (the landing
  instant produces junk frames).
- If enrolment is refused ("N of 14 presses agree, K needed"), the finger
  wasn't repeatable enough that round — try again, or a different finger.

The adaptive gallery learns each confident match, so recognition improves over
the first sittings. A quick way to seed it is to run `fprintd-verify` a dozen
times in your habitual posture right after enrolling.

## Operating point

The matcher tolerances and thresholds live in **fprintd's environment**, so you
can tune them without rebuilding. The recommended point (looser geometric
tolerance to absorb cross-session skin deformation, threshold scaled to match)
ships in [`extras/fprintd-tuning.conf`](extras/fprintd-tuning.conf). The
`.deb` activates it on install; on Arch install it by hand:

```bash
sudo install -Dm644 extras/fprintd-tuning.conf \
  /etc/systemd/system/fprintd.service.d/50-gm168-tuning.conf
sudo systemctl daemon-reload
sudo systemctl restart fprintd
```

Removing that file reverts to the conservative built-in defaults
(`SIGFM 0.75/0.05/0.05`, `TVERIFY=60`).

The shipped point is `SIGFM 0.80/0.08/0.08`, `TVERIFY=200`. On the one-operator
dataset (71 genuine / 69 impostor touches) it accepts ~15/71 genuine at **zero**
impostor accepts, versus ~10/71 for the older `0.85/0.10/0.10`, `TVERIFY=1000`
point — more genuine accepts at the same false-accept rate, once frames are
correctly oriented. The margin above the impostor ceiling is small (a few
impostor fingers), so a broader population may want a higher `TVERIFY`. You can
reproduce and re-sweep these numbers with [`hwtest/`](hwtest/).

Native SIGFM is a usable but weak fallback, not vendor-grade: the vendor engine
(`gm168-matchd`) reaches 67/71 offline and ~30/30 live on the same data. If you
have it set up, prefer it for daily use; SIGFM is the no-wine default.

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

Ubuntu / Debian:

```bash
sudo gm168-setup pam-disable                    # if you enabled it
sudo apt-get purge libfprint-goodix-gm168sec    # also removes the drop-in and the apt pin
sudo apt-get install libfprint-2-2 fprintd      # back to the stock library
```

Arch:

```bash
sudo pacman -S libfprint            # reinstall the official package
# remove the PAM lines you added and the tuning drop-in:
sudo sed -i '/pam_fprintd.so/d' /etc/pam.d/sudo
sudo rm -f /etc/systemd/system/fprintd.service.d/50-gm168-tuning.conf
sudo systemctl daemon-reload
```

The vendor-engine service, if installed: `sudo make uninstall` in `matchd/`.
The key stays in `/etc/goodix-gm168/` until you delete it.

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
  writes that placement into a per-enrollment sidecar
  (`/var/lib/fprint/goodix-gm168-adapt.bin`): a fixed ring of 48 slots in
  which each new placement overwrites the oldest one, so coverage follows your
  real placements. Re-enrolling or deleting the file resets it.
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

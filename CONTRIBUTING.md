# Contributing

Thanks for helping improve the Goodix GM168SEC libfprint support.

## Repository layout

This repo is an Arch package (`PKGBUILD`) that builds pristine upstream
libfprint and applies two patches:

- `0001-goodixgm168-capture-driver.patch` — USB/TLS-PSK transport, sensor
  init and capture, shared protocol/TLS code, build wiring, tests, hwdb.
- `0002-goodixgm168sigfm-matching-driver.patch` — the host-side SIFT matcher
  (SIGFM), the adaptive gallery, calibration and the operating point.

The patches are the source of truth for the drivers. They are plain
`git diff` output against the upstream `v1.94.100` tag.

## Building and testing

The fastest way to reproduce CI locally is the same container it uses:

```bash
docker run --rm -v "$PWD":/pkg -w /pkg archlinux:base-devel bash -euo pipefail -c '
  pacman -Syu --noconfirm --needed base-devel git namcap
  useradd -m builder; printf "builder ALL=(ALL) NOPASSWD: ALL\n" > /etc/sudoers.d/builder
  chown -R builder:builder /pkg
  sudo -u builder gpg --keyserver keyserver.ubuntu.com --recv-keys D4C501DA48EB797A081750939449C2F50996635F
  sudo -u builder makepkg -s --noconfirm            # builds + runs the test suite
  sudo -u builder makepkg --printsrcinfo | diff -u .SRCINFO -   # .SRCINFO must match
'
```

On an Arch host, just `makepkg -si` in a clone.

## Changing the drivers

Edit against upstream, then regenerate the patch:

```bash
git clone https://gitlab.freedesktop.org/libfprint/libfprint.git
cd libfprint && git checkout v1.94.100
git apply /path/to/0001-*.patch /path/to/0002-*.patch   # start from current state
# ...make changes, then regenerate the affected patch, e.g.:
git diff > /path/to/0002-goodixgm168sigfm-matching-driver.patch
```

After any PKGBUILD change, regenerate `.SRCINFO`:

```bash
makepkg --printsrcinfo > .SRCINFO
```

The driver's operating point (matcher tolerances and thresholds) is tunable at
runtime via environment variables — prefer adjusting those over hardcoding new
constants. See `extras/fprintd-tuning.conf` and the README.

## Commits

Sign off your commits (Developer Certificate of Origin):

```bash
git commit -s
```

Keep the two patches as coherent units; don't add a third patch that just
tweaks the driver — fold changes into `0002`.

## Releases

Maintainers cut a release by tagging with the package version:

```bash
git tag v1.94.100-1 && git push --tags
```

The `release` workflow builds the package and attaches it; `publish-aur` syncs
to the AUR when `AUR_SSH_PRIVATE_KEY` is configured.

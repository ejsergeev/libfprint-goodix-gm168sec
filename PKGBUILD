# Maintainer: Evgenii Sergeev <ejsergeev@gmail.com>
#
# libfprint with two added drivers for the Goodix GM168SEC fingerprint reader
# (USB 27c6:589a), which stock libfprint lists as unsupported:
#
#   * goodixgm168      - USB/TLS-PSK transport, sensor init, capture. Used for
#                        the one-time pre-shared-key provisioning bootstrap.
#   * goodixgm168sigfm - the matching driver. It runs a host-side SIFT matcher
#                        (SIGFM) instead of NBIS/Bozorth (which cannot work on
#                        this 13 mm2 sensor), with quality-gated enrollment,
#                        an adaptive gallery, and an env-tunable operating
#                        point. It wins device binding by default.
#
# This is a drop-in replacement for the system libfprint: same soname, same
# exported symbols, same file list, plus the two drivers. It is pinned to the
# libfprint release the Arch package currently ships (see pkgver); bump pkgver
# to track a new release once the patches are refreshed against it.

pkgname=libfprint-goodix-gm168sec
_pkgname=libfprint
pkgver=1.94.100
pkgrel=10
pkgdesc="libfprint with a driver for the Goodix GM168SEC (27c6:589a) reader, using a host-side SIFT matcher (SIGFM)"
url="https://github.com/ejsergeev/libfprint-goodix-gm168sec"
arch=(x86_64)
license=(LGPL-2.1-or-later)
depends=(
  libgcc
  glib2
  glibc
  libgudev
  libgusb
  opencv
  openssl
  pixman
)
makedepends=(
  git
  glib2-devel
  gobject-introspection
  gtk-doc
  meson
  python-cairo
  python-gobject
  systemd
)
checkdepends=(
  cairo
  umockdev
)
provides=(libfprint "libfprint-2.so")
conflicts=(libfprint)
replaces=(libfprint)
options=(!debug)
source=(
  "git+https://gitlab.freedesktop.org/libfprint/libfprint.git?signed#tag=v$pkgver"
  0001-goodixgm168-capture-driver.patch
  0002-goodixgm168sigfm-matching-driver.patch
)
b2sums=('SKIP'
        '265129dcc72bd84bf273a2ef808334134b046cfbfbe8ad5e5e37a41bdac376867f9a96c16981f9fe7ff89d92f89177e51a8fa157a7c69c8418ec7470aa4774d1'
        '100806b950772211b078799124a135b41c66ac3cdb532b34f89403ac0910c90cec3d4a0e9f4b10e5e1527c8e764e49034211dc925ed52fa95dd5a7fce4c10737')
validpgpkeys=(
  D4C501DA48EB797A081750939449C2F50996635F # Marco Trevisan (Trevino) <mail@3v1n0.net>
)

prepare() {
  cd "$_pkgname"
  patch -Np1 < "$srcdir/0001-goodixgm168-capture-driver.patch"
  patch -Np1 < "$srcdir/0002-goodixgm168sigfm-matching-driver.patch"
}

build() {
  local meson_options=(
    -D drivers=all
    -D installed-tests=false
  )
  arch-meson "$_pkgname" build "${meson_options[@]}"
  meson compile -C build
}

check() {
  # Upstream's suite has an occasional flake under parallel umockdev load (the
  # egis_etu905 virtual-device test). Run in parallel first; on failure retry
  # serially, which avoids that contention. A real regression fails both.
  meson test -C build --print-errorlogs \
    || meson test -C build --print-errorlogs --num-processes 1
}

package() {
  meson install -C build --destdir "$pkgdir"
}

# vim:set sw=2 sts=-1 et:

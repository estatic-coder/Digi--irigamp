# Maintainer: Zeraphynx <zeraphynx@archlinux>
pkgname=antigravity-guitar-amp
pkgver=1.0.0
pkgrel=1
pkgdesc="Low-latency virtual guitar amplifier, 12 stompboxes, and FIR cab convolver for analog iRig"
arch=('x86_64')
url="https://github.com/zeraphynx/antigravity-guitar-amp"
license=('MIT')
depends=('alsa-lib' 'gtk3' 'webkit2gtk-4.1')
makedepends=('gcc' 'make' 'pkgconf')
source=()

build() {
    cd "$startdir"
    make
}

package() {
    cd "$startdir"
    install -Dm755 desktop_amp "$pkgdir/usr/bin/antigravity-guitar-amp"
    install -Dm755 guitar_amp_cli "$pkgdir/usr/bin/antigravity-guitar-amp-cli"
    install -Dm644 ui/icon.svg "$pkgdir/usr/share/icons/hicolor/scalable/apps/antigravity-guitar-amp.svg"
    install -Dm644 antigravity-guitar-amp.desktop "$pkgdir/usr/share/applications/antigravity-guitar-amp.desktop"
    
    # Install IR profiles
    mkdir -p "$pkgdir/usr/share/antigravity-guitar-amp/ir_profiles"
    install -m644 ir_profiles/*.wav "$pkgdir/usr/share/antigravity-guitar-amp/ir_profiles/"
}

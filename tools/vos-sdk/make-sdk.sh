#!/bin/sh
# Copyright 2026, Ian Dumych, idumych@gmail.com. (beos-app-platforms template)
# SPDX-License-Identifier: MIT
# make-sdk.sh — a link-time SDK for VitruvianOS 0.7.0 from V\OS's own packages (vos for the
# libraries, vos-dev for headers and vos.pc, vos-buildtools for rc/xres/resattr), so an app can
# be compiled, linked and packaged as a .deb without a VitruvianOS machine.
#
#   sh tools/vos-sdk/make-sdk.sh [WORK_DIR]        (default ./.vos-sdk)
#   . WORK_DIR/sdk/env.sh && make deb
#
# Needs curl, sha256sum and dpkg-deb (Arch: pacman -S dpkg). Runs on amd64 or arm64; for the
# release .debs, build in Debian trixie (V\OS's userland, glibc 2.41), as deb.yml does.
#
# None of these libraries go into the package: the app uses the ones installed on
# VitruvianOS. The link proves every symbol the app needs is exported by 0.7.0.
set -eu

VOS_VERSION=0.7.0
# The repo's stable-nightly build of 0.7.0 (commit 91a15a1; it pruned the 0.7.0 release's own
# build, git250.5902691, on 2026-12-16). The repo has no release
# suite, so the debs are pinned by hash.
# shortcut: fails once the repo prunes this build; then pin the newest build of the tag.
VOS_DEB=0.7.0+git262.91a15a1-1
POOL=https://repo.v-os.dev/pool/main/v
WORK=$(mkdir -p "${1:-.vos-sdk}" && cd "${1:-.vos-sdk}" && pwd)
SDK=$WORK/sdk

case "$(uname -m)" in
	x86_64) ARCH=amd64; SUMS="
61450550c6c8136fe8d7e208f26e532e80c7d934436097bf488811e531605747 vos
97d6167a8b5507aae538d712c33fec93d5e2208aa04708d0a4f460ff6e432f01 vos-dev
2a671bfef7f7b945fa4e3ccbf2740757df1c759cb4ab04beb56a5e8d283b79d3 vos-buildtools" ;;
	aarch64) ARCH=arm64; SUMS="
b5e05206e14390d42433eca9348dad8bd3573d26bccaac36983e371dd5321692 vos
f72674b75f32c1b5ad549bf0a13467e6e6781b482a9deaa9f4c880537634c5f7 vos-dev
f3940221578164690de2d7bb117ceb041d3ca0f40ab37ca4c006879fad40ae06 vos-buildtools" ;;
	*) echo "make-sdk: unsupported architecture $(uname -m)" >&2; exit 1 ;;
esac

rm -rf "$SDK" "$WORK/root"; mkdir -p "$WORK/debs" "$WORK/root" "$SDK/lib" "$SDK/bin"
echo "$SUMS" | while read -r sum pkg; do
	[ -n "$pkg" ] || continue
	deb=$WORK/debs/${pkg}_${VOS_DEB}_$ARCH.deb
	[ -f "$deb" ] || curl -fsSL -o "$deb" "$POOL/$pkg/${pkg}_${VOS_DEB}_$ARCH.deb"
	echo "$sum  $deb" | sha256sum -c --quiet
	dpkg-deb -x "$deb" "$WORK/root"
done

R=$WORK/root
cp -a "$R/usr/include" "$SDK/include"
# vos-dev's private headers (Tracker, app_server, AboutWindow.h…): apps that need them
# use $VOS_PRIVATE, which is /system/develop/headers/private on V\OS itself.
cp -a "$R/system/develop/headers/private" "$SDK/include/private"
cp -a "$R"/lib/lib*.so* "$R"/usr/lib/lib*.so "$R"/lib/*.a "$SDK/lib/"
cp "$R"/usr/lib/vos/buildtools/rc "$R"/usr/lib/vos/buildtools/xres \
	"$R"/usr/lib/vos/buildtools/resattr "$SDK/bin/"
# shortcut: 0.7.0's arm64 vos-buildtools holds x86-64 binaries (Vitruvian#351), so arm64 builds rc, xres and
# resattr from the tag's source (needs git cmake ninja-build bison flex libfl-dev
# zlib1g-dev); drop this once the arm64 package is native.
if [ "$ARCH" = arm64 ]; then
	[ -d "$WORK/src" ] || git clone -q --depth 1 --branch "$VOS_VERSION" \
		https://github.com/VitruvianOS/Vitruvian.git "$WORK/src"
	mkdir -p "$WORK/src/buildtools"
	( cd "$WORK/src/buildtools" &&
	  cmake -DBUILDTOOLS_MODE=1 -DVOS_DYNAMIC_LINKER=/lib/ld-linux-aarch64.so.1 .. -GNinja &&
	  ninja )
	B=$WORK/src/buildtools/src/bin
	cp "$B/rc/rc" "$B/xres" "$B/resattr" "$SDK/bin/"
fi
sed -e "s|^prefix=.*|prefix=$SDK|" -e "s|^libdir=.*|libdir=$SDK/lib|" \
	-e "s|-I/usr/include|-I$SDK/include|g" -e "s|^Version: *$|Version: $VOS_VERSION|" \
	"$R"/usr/lib/*/pkgconfig/vos.pc > "$SDK/lib/vos.pc"

# libbe needs libnm, libre, libvpx and ICU 76, which a build machine needn't have: leave
# them to the V\OS the app runs on. The app's own undefined symbols still fail the link.
cat > "$SDK/env.sh" <<EOF
# source me: . $SDK/env.sh
export PATH="$SDK/bin:\$PATH"
export PKG_CONFIG_PATH="$SDK/lib"
export LDFLAGS="-L$SDK/lib -Wl,-rpath-link=$SDK/lib -Wl,--unresolved-symbols=ignore-in-shared-libs"
export VOS_VERSION=$VOS_VERSION
export VOS_PRIVATE=$SDK/include/private
EOF
echo "VitruvianOS $VOS_VERSION SDK ($ARCH) in $SDK"
echo "Use it with:   . $SDK/env.sh && make deb"

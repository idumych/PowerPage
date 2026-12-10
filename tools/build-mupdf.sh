#!/bin/sh
# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
#
# build-mupdf.sh VERSION PREFIX [WORKDIR]
#
# Builds MuPDF's static libraries from the release tarball into PREFIX, for
# the host tests on a machine without a MuPDF package:
#
#   tools/build-mupdf.sh 1.20.3 ~/Projects/PowerPage-deps/mupdf-1.20.3
#   make test MUPDF_PREFIX=~/Projects/PowerPage-deps/mupdf-1.20.3
#
# The libraries MuPDF bundles that other libraries in the same program
# also use come from the system, as in the distributions' and HaikuPorts'
# builds: libjpeg, OpenJPEG and zlib (Leptonica links them; a second,
# bundled libjpeg crashes its JPEG writer), FreeType and HarfBuzz (Pango
# on Cosmoe; MuPDF's copy of hb_blob_create_from_file crashed the app),
# and jbig2dec and gumbo when installed. lcms2mt and MuJS stay bundled:
# the system has no lcms2mt, and MuPDF wants its own MuJS. The link flags
# for the system libraries go to PREFIX/lib/mupdf-system-libs, which the
# Makefile reads. Needs those -dev packages, a C compiler, pkg-config and
# curl.
set -eu

version=${1:?usage: build-mupdf.sh VERSION PREFIX [WORKDIR]}
prefix=${2:?usage: build-mupdf.sh VERSION PREFIX [WORKDIR]}
work=${3:-$(dirname "$prefix")/src}

mkdir -p "$work/dl"
tarball="$work/dl/mupdf-$version-source.tar.gz"
if [ ! -f "$tarball" ]; then
	curl -fL -o "$tarball.part" \
		"https://mupdf.com/downloads/archive/mupdf-$version-source.tar.gz"
	mv "$tarball.part" "$tarball"
fi
rm -rf "$work/mupdf-$version-source"
tar -C "$work" -xzf "$tarball"
cd "$work/mupdf-$version-source"
system="LIBJPEG OPENJPEG ZLIB FREETYPE HARFBUZZ"
libs="-ljpeg -lopenjp2 -lz $(pkg-config --libs freetype2 harfbuzz)"
for pc in freetype2 harfbuzz libjpeg libopenjp2 zlib; do
	pkg-config --exists $pc || { echo "build-mupdf.sh: needs $pc" >&2; exit 1; }
done
if [ -f /usr/include/jbig2.h ] || pkg-config --exists jbig2dec; then
	system="$system JBIG2DEC"
	libs="$libs -ljbig2dec"
fi
if pkg-config --exists gumbo; then
	system="$system GUMBO"
	libs="$libs $(pkg-config --libs gumbo)"
fi
flags=""
for lib in $system; do
	flags="$flags USE_SYSTEM_$lib=yes"
done
# 1.20's sources predate C23 (bool as an identifier); newer ones don't mind.
# shellcheck disable=SC2086
make -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" \
	HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no build=release $flags \
	XCFLAGS="-fPIC -std=gnu17" prefix="$prefix" install-libs
echo "$libs" > "$prefix/lib/mupdf-system-libs"
echo "MuPDF $version installed in $prefix (system: $system)"

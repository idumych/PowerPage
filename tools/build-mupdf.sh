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
# libjpeg, OpenJPEG and zlib come from the system, as in the distributions'
# and HaikuPorts' builds: Leptonica links the system's copies, and a second,
# bundled libjpeg in the same program crashes (its internal functions
# replace the system's at run time). Needs those -dev packages, a C
# compiler and curl.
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
# 1.20's sources predate C23 (bool as an identifier); newer ones don't mind.
make -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" \
	HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no build=release \
	USE_SYSTEM_LIBJPEG=yes USE_SYSTEM_OPENJPEG=yes USE_SYSTEM_ZLIB=yes \
	XCFLAGS="-fPIC -std=gnu17" prefix="$prefix" install-libs
echo "MuPDF $version installed in $prefix"

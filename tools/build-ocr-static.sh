#!/bin/sh
# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
#
# build-ocr-static.sh: static Tesseract 5.5.5 and Leptonica 1.87.0 for the
# Renku/Haiku .hpkg, so the package needs no Tesseract or Leptonica package
# (Renku's repositories have none yet, and HaikuPorts' GCC 15 builds would
# pull in gcc_syslibs 15: RenkuOS/Source#1200). Build them with the
# system's own gcc 13 on Renku, then `make OCR_PREFIX=<prefix>`.
#
#   sh tools/build-ocr-static.sh fetch WORK          (any host with autotools)
#   sh tools/build-ocr-static.sh build WORK PREFIX   (on Renku/Haiku)
#
# fetch downloads the release sources and the English and orientation
# models (tessdata_fast 4.1.0, Apache-2.0) into WORK, checks them, and runs
# Tesseract's autogen.sh there (Renku has no autotools without GCC 15 ports).
# build configures both static-only (Leptonica with JPEG only: the engine
# reads and writes images through MuPDF; no OpenMP, no ScrollView) and
# installs them into PREFIX. WORK/tessdata then holds what the package
# bundles in data/PowerPage/tessdata (packaging/build-hpkg.sh, TESSDATA_DIR).
set -eu

LEPT=leptonica-1.87.0
LEPT_URL=https://github.com/DanBloomberg/leptonica/releases/download/1.87.0/$LEPT.tar.gz
LEPT_SHA=c73363397f96eb1295602bf44d708a994ad42046c791bf03ea0505d829bdb6a7
TESS=tesseract-5.5.5
TESS_URL=https://github.com/tesseract-ocr/tesseract/archive/5.5.5.tar.gz
TESS_SHA=b02cf6f37cfc95be5bf7e4b2d39e51997b1ac41f7beb4e2bd16777bb67561c79
DATA_URL=https://github.com/tesseract-ocr/tessdata_fast/raw/4.1.0
ENG_SHA=7d4322bd2a7749724879683fc3912cb542f19906c83bcc1a52132556427170b2
OSD_SHA=9cf5d576fcc47564f11265841e5ca839001e7e6f38ff7f7aacf46d15a96b00ff

get() { # URL FILE SHA256
	[ -f "$2" ] || curl -fsSL -o "$2" "$1"
	echo "$3  $2" | sha256sum -c - >/dev/null \
		|| { echo "build-ocr-static: $2: checksum mismatch" >&2; exit 1; }
}

case "${1:-}" in
fetch)
	W=$2; mkdir -p "$W/tessdata"; cd "$W"
	get $LEPT_URL $LEPT.tar.gz $LEPT_SHA
	get $TESS_URL $TESS.tar.gz $TESS_SHA
	get $DATA_URL/eng.traineddata tessdata/eng.traineddata $ENG_SHA
	get $DATA_URL/osd.traineddata tessdata/osd.traineddata $OSD_SHA
	[ -f tessdata/LICENSE ] || curl -fsSL -o tessdata/LICENSE $DATA_URL/LICENSE
	rm -rf $LEPT $TESS
	tar xzf $LEPT.tar.gz
	tar xzf $TESS.tar.gz
	# Haiku has no librt: don't link the command-line programs with -lrt
	sed -i 's/^    \*android\*|openbsd\*)$/    *android*|openbsd*|haiku*)/' \
		$TESS/configure.ac
	grep -q 'openbsd\*|haiku\*)' $TESS/configure.ac \
		|| { echo "build-ocr-static: configure.ac fix failed" >&2; exit 1; }
	(cd $TESS && ./autogen.sh >/dev/null)
	echo "fetched into $W"
	;;
build)
	W=$2; PREFIX=$3; J=${J:-4}; cd "$W"
	gcc --version | head -1
	# The guest's clock may differ from the host's: never let make rerun
	# the autotools (Renku has none)
	NOAUTO="ACLOCAL=true AUTOMAKE=true AUTOCONF=true AUTOHEADER=true"
	(cd $LEPT && ./configure --prefix="$PREFIX" --disable-shared \
		--enable-static --without-zlib --without-libpng --without-giflib \
		--without-libtiff --without-libwebp --without-libwebpmux \
		--without-libopenjpeg --disable-programs CFLAGS=-O2 >../lept-configure.log \
		&& make -j$J $NOAUTO >../lept-make.log \
		&& make install $NOAUTO >../lept-install.log)
	(cd $TESS && PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" ./configure \
		--prefix="$PREFIX" --disable-shared --enable-static \
		--disable-graphics --disable-openmp --disable-doc \
		--without-archive --without-curl CXXFLAGS=-O2 >../tess-configure.log \
		&& make -j$J $NOAUTO >../tess-make.log \
		&& make install $NOAUTO >../tess-install.log)
	ls "$PREFIX/lib/libtesseract.a" "$PREFIX/lib/libleptonica.a"
	;;
*)
	sed -n '2,20s/^# \{0,1\}//p' "$0" >&2; exit 2 ;;
esac

# Copyright 2026, Ian Dumych, idumych@gmail.com.
# SPDX-License-Identifier: MIT
#
# PowerPage, from the beos-app-platforms Makefile template. Builds on
# Haiku/Renku, VitruvianOS (V\OS, a BeOS-like OS based on Linux) and Linux
# with Cosmoe (Hokku) from the same sources.
#
#   make              -> ./PowerPage
#   make ENGINE=stub  -> with the placeholder engine (no MuPDF/Tesseract)
#   make test     -> host-side unit tests (any OS, no BeAPI needed)
#   make install  -> copies the app to your apps folder
#
# Contract the packaging scripts rely on:
#   - `make` leaves the binary at ./$(NAME) and the compiled resources at
#     obj/$(NAME).rsrc (V\OS, Haiku) or obj/$(NAME).rsrc.o (Cosmoe);
#   - CXXFLAGS/LDFLAGS from the command line ADD to ours (override), after
#     OPT (default -O2 -g);
#   - COSMOE_ROOT selects the Cosmoe install;
#   - HAIKU_CROSS=1 (with tools/haiku-arm64's env.sh sourced) cross-compiles for
#     Haiku arm64.

.DEFAULT_GOAL := all
NAME     := PowerPage
# data/PowerPage.rdef + data/toolbar-icons.rdef, joined (rc has no #include)
RDEF     := obj/PowerPage.rdef
CXX      ?= g++
# optimisation and debug info: OPT=-O0 changes them; CXXFLAGS (a packager's
# hardening flags) adds to them
OPT      ?= -O2 -g
override CXXFLAGS := $(OPT) $(CXXFLAGS) -std=c++17 -Wall -Wno-multichar
UNAME    := $(shell uname -s)
VOS_HEADERS ?= /system/develop/headers
COSMOE_ROOT ?= /usr
VOS_ARCH := $(if $(filter aarch64,$(shell uname -m)),arm64,$(shell uname -m))

# All .cpp files, with their directories. Header dirs go in INCLUDES.
# The engine (src/core/Engine.h): "mupdf" is the real one (MuPDF, Tesseract,
# Leptonica, in src/core/engine); "stub" a placeholder that needs no
# libraries, used until the real one lands and for UI work.
ENGINE   ?= $(if $(wildcard src/core/engine/*.cpp),mupdf,stub)
ifeq ($(ENGINE),stub)
  ENGINE_SRCS := src/core/stub/EngineStub.cpp
  ENGINE_LIBS :=
else
  ENGINE_SRCS := $(wildcard src/core/engine/*.cpp)
  # MuPDF: MUPDF_PREFIX=dir for a local build by tools/build-mupdf.sh
  # (static, with the system's libjpeg, OpenJPEG and zlib); Haiku's package
  # is a shared libmupdf; Debian trixie ships a shared one with mupdf.pc;
  # Ubuntu 24.04 a static one whose mupdf.pc leaves out harfbuzz.
  # A static MuPDF's symbols (and whatever it bundles) stay out of the
  # program's dynamic symbol table, which --export-dynamic (Cosmoe) would
  # otherwise fill: shared libraries must find their own copies.
  MUPDF_HIDE := -Wl,--exclude-libs,libmupdf.a:libmupdf-third.a
  ifneq ($(MUPDF_PREFIX),)
    ENGINE_CFLAGS := -I$(MUPDF_PREFIX)/include
    # The system libraries it was built with (lib/mupdf-system-libs);
    # MUPDF_EXTRA_LIBS for a MuPDF built some other way.
    MUPDF_LIBS := -L$(MUPDF_PREFIX)/lib -lmupdf -lmupdf-third \
                  $(or $(shell cat $(MUPDF_PREFIX)/lib/mupdf-system-libs 2>/dev/null),-ljpeg -lopenjp2 -lz) \
                  $(MUPDF_EXTRA_LIBS) $(MUPDF_HIDE)
  else ifeq ($(UNAME),Haiku)
    MUPDF_LIBS := -lmupdf
  else ifeq ($(shell pkg-config --exists mupdf 2>/dev/null && echo yes),yes)
    ENGINE_CFLAGS := $(shell pkg-config --cflags mupdf)
    MUPDF_LIBS := $(shell pkg-config --static --libs mupdf)
    ifneq ($(wildcard /usr/lib/libmupdf-third.a),)
      MUPDF_LIBS += -lharfbuzz -lfreetype $(MUPDF_HIDE)
    endif
  else
    MUPDF_LIBS := -lmupdf
  endif
  # Tesseract and Leptonica (the library is libleptonica from 1.83 on,
  # liblept before; pkg-config knows which). OCR=no, or no Tesseract 4 or
  # later (HaikuPorts has 3.05), builds without text recognition and
  # orientation detection; deskew needs only Leptonica.
  # Without pkg-config (a stock Haiku), Tesseract's version.h decides.
  TESS_MAJOR = $(shell cat /boot/system/develop/headers/tesseract/version.h \
                 /boot/system/non-packaged/develop/headers/tesseract/version.h \
                 2>/dev/null | sed -n 's/^\#define TESSERACT_MAJOR_VERSION  *//p' | head -1)
  # OCR_PREFIX=dir instead: a static libtesseract.a and libleptonica.a
  # (Leptonica built with JPEG only) linked into the app, so its package
  # needs no Tesseract or Leptonica package (the Renku .hpkg).
  ifneq ($(OCR_PREFIX),)
    OCR ?= yes
    ENGINE_CFLAGS += -I$(OCR_PREFIX)/include
    LEPT_LIBS := $(OCR_PREFIX)/lib/libleptonica.a -ljpeg
  else
    OCR ?= $(if $(shell pkg-config --atleast-version=4.0 tesseract 2>/dev/null && echo yes),yes,$(if $(filter-out 0 1 2 3,$(TESS_MAJOR)),yes,no))
    LEPT_LIBS := $(or $(shell pkg-config --libs lept 2>/dev/null),-lleptonica)
  endif
  ifeq ($(OCR)$(OCR_PREFIX),yes)
    OCR_LIBS := $(or $(shell pkg-config --libs tesseract 2>/dev/null),-ltesseract) $(LEPT_LIBS)
  else ifeq ($(OCR),yes)
    OCR_LIBS := $(OCR_PREFIX)/lib/libtesseract.a $(LEPT_LIBS)
  else
    ENGINE_CFLAGS += -DPP_NO_TESSERACT
    OCR_LIBS := $(LEPT_LIBS)
  endif
  ENGINE_LIBS := $(MUPDF_LIBS) $(OCR_LIBS) -lm
endif
# Portable core (no BeAPI headers) and the BeAPI app
CORE_SRCS := $(wildcard src/core/*.cpp src/core/journal/*.cpp) $(ENGINE_SRCS)
SRCS     := $(CORE_SRCS) $(wildcard src/app/*.cpp src/app/canvas/*.cpp)
INCLUDES := src/core src/core/journal src/app src/app/canvas
# Libraries beyond the BeAPI (same on every platform), e.g. -lsqlite3 -lcrypto.
# An app that uses B_TRANSLATE needs -llocalestub (Haiku and Hokku both ship it).
APP_LIBS := $(ENGINE_LIBS) -llocalestub
# Files the .rdef imports (icons, PNG resources), so changing one rebuilds
RSRC_DEPS := data/PowerPage.rdef data/toolbar-icons.rdef

# Header dirs for V\OS builds only, e.g. src/vos with a copy of V\OS's private
# AboutWindow.h (references/vitruvianos.md § About window). V\OS builds define APP_VOS.
VOS_INCLUDES := src/vos

override CXXFLAGS += $(addprefix -I,$(INCLUDES)) $(ENGINE_CFLAGS)

ifneq ($(HAIKU_CROSS),)
  # Haiku arm64, cross-compiled on Linux: . <work>/env.sh from
  # tools/haiku-arm64/make-sysroot.sh, then make HAIKU_CROSS=1
  PLATFORM     := Haiku
  # (and tools/haiku-arm64/build-deps.sh's static libraries, if the app needs any)
  override CXXFLAGS += $(HAIKU_CROSS_CFLAGS) -I$(HAIKU_ARM64)/deps/include
  override LDFLAGS  += $(HAIKU_CROSS_LDFLAGS) -L$(HAIKU_ARM64)/deps/lib
  LIBS         := -lbe -ltracker -ltranslation -lnetwork $(APP_LIBS)
  RESOURCES     = rc -o obj/$(NAME).rsrc $(RDEF) && xres -o $@ obj/$(NAME).rsrc
else ifeq ($(UNAME),Haiku)
  PLATFORM     := Haiku
  LIBS         := -lbe -ltracker -ltranslation -lnetwork $(APP_LIBS)
  INSTALL_DIR  := $(shell finddir B_USER_NONPACKAGED_DIRECTORY)/apps
  RESOURCES     = rc -o obj/$(NAME).rsrc $(RDEF) && xres -o $@ obj/$(NAME).rsrc
else
  ifeq ($(shell pkg-config --exists vos 2>/dev/null && echo yes),yes)
    # VitruvianOS with vos-dev (pkg-config), or a link-time SDK's env.sh
    PLATFORM    := VitruvianOS
    override CXXFLAGS += $(shell pkg-config --cflags vos) -fPIC -DAPP_VOS \
                   -I$(shell pkg-config --variable=includedir vos)/os/be_apps/Tracker \
                   $(addprefix -I,$(VOS_INCLUDES))
    LIBS        := $(shell pkg-config --libs vos) -ltracker -ltranslation $(APP_LIBS)
  else ifneq ($(wildcard $(VOS_HEADERS)/os/BeBuild.h),)
    # VitruvianOS 0.6.x: headers in the system package, no pkg-config
    PLATFORM    := VitruvianOS
    VOS_DIRS    := . os os/app os/drivers os/kernel os/support os/storage \
                   os/translation os/config os/add-ons/file_system \
                   os/add-ons/graphics os/add-ons/registrar \
                   os/add-ons/network_settings os/arch/$(VOS_ARCH) os/device \
                   os/drivers/bus os/game os/interface os/locale \
                   os/locale/tools os/mail os/net os/posix/compat/sys \
                   os/add-ons/input_server os/add-ons/tracker os/opengl \
                   os/media2 posix build build/config_headers config \
                   os/be_apps/Tracker
    override CXXFLAGS += $(addprefix -I$(VOS_HEADERS)/,$(VOS_DIRS)) \
                   -include LinuxBuildCompatibility.h -fPIC -DAPP_VOS \
                   $(addprefix -I,$(VOS_INCLUDES))
    LIBS        := -lbe -lroot -ltracker -ltranslation $(APP_LIBS)
  else ifneq ($(wildcard $(COSMOE_ROOT)/include/os/app/Application.h),)
    # Plain Linux with Cosmoe (the BeAPI as a library on X11/Wayland)
    PLATFORM    := Cosmoe
    # Haiku's compiler also searches os/add-ons/graphics (Accelerant.h)
    COSMOE_DIRS := config os os/add-ons/graphics os/app os/game os/interface \
                   os/kernel os/locale \
                   os/media os/net os/storage os/support os/translation \
                   os/be_apps/Tracker private/interface private/shared \
                   private/support posix
    override CXXFLAGS += -I$(COSMOE_ROOT)/include \
                   $(addprefix -I$(COSMOE_ROOT)/include/,$(COSMOE_DIRS)) \
                   -DAPP_COSMOE -fPIC
    # libbe finds Cosmoe's add-ons and data next to itself, so the AppImage
    # (bin/App + lib/) works wherever it is mounted.
    COSMOE_RPATH ?= $$ORIGIN/../lib
    # --export-dynamic, as Haiku links apps: archived objects (replicants)
    # are instantiated by looking up Class::Instantiate() in the app.
    LIBS        := -L$(COSMOE_ROOT)/lib -lbe -ltracker $(APP_LIBS) \
                   -Wl,-rpath,'$(COSMOE_RPATH)' -Wl,--export-dynamic
    INSTALL_DIR := $(HOME)/.local/bin
    # Cosmoe reads resources from a .cosmoe_rsrc section linked into the app
    EXTRA_OBJS  := obj/$(NAME).rsrc.o
    RESOURCES    = true
  else
    PLATFORM    := none
  endif
  ifeq ($(PLATFORM),VitruvianOS)
    INSTALL_DIR := $(or $(shell finddir B_USER_NONPACKAGED_DIRECTORY 2>/dev/null),$(HOME)/config/non-packaged)/apps
    # V\OS keeps the signature both as resources and as attributes; the
    # host-built xres/resattr need absolute paths.
    RESOURCES    = rc -o $(CURDIR)/obj/$(NAME).rsrc $(CURDIR)/$(RDEF) \
                   && xres -o $(CURDIR)/$@ $(CURDIR)/obj/$(NAME).rsrc \
                   && resattr -O -o $(CURDIR)/$@ $(CURDIR)/obj/$(NAME).rsrc
  endif
endif

OBJS := $(patsubst %.cpp,obj/%.o,$(SRCS))

$(RDEF): $(RSRC_DEPS)
	@mkdir -p obj
	cat $(RSRC_DEPS) > $@

all: check-platform $(NAME)

check-platform:
ifeq ($(PLATFORM),none)
	@echo "$(NAME) needs Haiku, VitruvianOS, or Linux with Cosmoe."
	@echo "V\OS: pkg-config vos, or headers in $(VOS_HEADERS)."
	@echo "Linux: Cosmoe installed under COSMOE_ROOT=$(COSMOE_ROOT)."
	@false
endif

obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# Header dependencies, so editing a header rebuilds what includes it
-include $(OBJS:.o=.d)

obj/$(NAME).rsrc.o: $(RDEF) $(RSRC_DEPS)
	@mkdir -p obj
	LD_LIBRARY_PATH=$(COSMOE_ROOT)/lib $(COSMOE_ROOT)/bin/rc -o obj/$(NAME).rsrc $(RDEF)
	cd obj && ld -r -b binary $(NAME).rsrc -o $(NAME).rsrc.o
	objcopy --rename-section .data=.cosmoe_rsrc \
		--add-section .note.GNU-stack=/dev/null \
		--set-section-flags .note.GNU-stack=noload,readonly obj/$(NAME).rsrc.o

$(NAME): $(OBJS) $(EXTRA_OBJS) $(RDEF) $(RSRC_DEPS)
	@mkdir -p obj
	$(CXX) $(LDFLAGS) $(OBJS) $(EXTRA_OBJS) -o $@ $(LIBS)
	$(RESOURCES)
	@if command -v mimeset >/dev/null 2>&1; then mimeset -f $@; fi

deb: all
	sh packaging/build-deb.sh

hpkg:
	sh packaging/build-hpkg.sh

# Host-side tests: only portable code (src/core), no BeAPI headers.
# SANITIZE=1 builds them with AddressSanitizer and UBSan (in obj/host-san).
# The engine tests use documents made by tools/make-test-pdfs.py (Python 3
# with Pillow) in obj/fixtures, or FIXTURES_FROM's copies (below).
HOST_CXX ?= $(CXX)
HOST_DIR := obj/host$(if $(SANITIZE),-san)
SANITIZE_FLAGS := -fsanitize=address -fsanitize=undefined \
                  -fno-omit-frame-pointer -fno-sanitize-recover=undefined
HOST_FLAGS := $(if $(SANITIZE),$(SANITIZE_FLAGS))
# tests/engine: the real engine's own tests (MuPDF, OCR, deskew).
TEST_SRCS := $(wildcard tests/*.cpp tests/journal/*.cpp) $(CORE_SRCS) \
             $(if $(filter mupdf,$(ENGINE)),$(wildcard tests/engine/*.cpp))
TEST_OBJS := $(patsubst %.cpp,$(HOST_DIR)/%.o,$(TEST_SRCS))
FIXTURES := obj/fixtures/.made

$(HOST_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(HOST_CXX) -std=c++17 -O1 -g -Wall $(HOST_FLAGS) -Isrc/core -Isrc/core/journal -Isrc/core/engine -Itests $(ENGINE_CFLAGS) -MMD -MP -c $< -o $@

-include $(TEST_OBJS:.o=.d)

$(HOST_DIR)/run-tests: $(TEST_OBJS)
	$(HOST_CXX) $(HOST_FLAGS) $(TEST_OBJS) -o $@ $(ENGINE_LIBS) -lpthread

# FIXTURES_FROM=dir: copy documents made elsewhere (a Renku build machine
# without Python and Pillow).
$(FIXTURES): tools/make-test-pdfs.py
	@mkdir -p obj/fixtures
	$(if $(FIXTURES_FROM),cp $(FIXTURES_FROM)/* obj/fixtures/,python3 tools/make-test-pdfs.py obj/fixtures)
	@touch $@

test: $(HOST_DIR)/run-tests $(if $(filter mupdf,$(ENGINE)),$(FIXTURES))
	@mkdir -p obj/host
	$(HOST_DIR)/run-tests

install: all
	mkdir -p "$(INSTALL_DIR)"
	cp $(NAME) "$(INSTALL_DIR)/"
	@if command -v mimeset >/dev/null 2>&1; then mimeset -f "$(INSTALL_DIR)/$(NAME)"; fi

clean:
	rm -rf obj $(NAME)

.PHONY: all check-platform test install clean deb hpkg

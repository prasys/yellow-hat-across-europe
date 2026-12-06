# The Little Girl in the Yellow Hat: Madeline's games on a modern Mac (or
# Linux, Windows), by static recompilation. The Master Launcher lists every
# game in games/catalog.json.
#   make extract ISO=/path/to/your.iso    unpack your own disc into game/cd
#   make                                  lift MADEURO.EXE and build build/madeline (European Adventures)
#   make GAME=mate                        lift MATE.EXE and build build/mate/madeline-mate (The Magnificent Puppet Show)
#   make run                              play
#   make launch                           build the app (settings + Play button) and open it
PCRECOMP := third_party/pcrecomp
HLE      := $(PCRECOMP)/runtime/win32hle
# The game to build (src/games/$(GAME)): euro, the default, is Madeline:
# European Adventures (MADEURO.EXE, Win32, on win32hle), as build/madeline;
# mate is Madeline and the Magnificent Puppet Show (MATE.EXE, Win16, on
# src/runtime/win16), as build/mate/madeline-mate.
GAME     ?= euro
ifeq ($(GAME),euro)
CD       ?= game/cd
RUNTIME  := win32
LIFT_EXE := $(CD)/MADEURO.EXE
else
CD       ?= game/$(GAME)-cd
RUNTIME  := win16
LIFT_EXE := $(CD)/MATE/MATE.EXE
endif
CC       ?= cc
OPT      ?= -O2
GENOPT   ?= -O1
# The guest's 4 GB sits at one fixed host address (pcrecomp's "based" memory).
DEFS     := -DRECOMP_MEM_BASE=0x100000000000ull
SDL      := $(shell pkg-config --cflags sdl2 SDL2_ttf)
UNAME    := $(shell uname -s)
WARN     := -Wall -Wno-unused-function -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-label
# make STUB=1: no game at all (CI). An empty lift stands in for the real one,
# so the host and pcrecomp's runtime are at least compiled and linked. It is
# kept apart, in build/stub (build/stub-mate for GAME=mate), and never touches
# a real build. Each game has its own folder, so neither clobbers the other.
ifeq ($(GAME),euro)
B        := $(if $(STUB),build/stub,build)
else
B        := $(if $(STUB),build/stub-$(GAME),build/$(GAME))
endif
# The Master Launcher's folder is the same whichever game is being built, so
# `make GAME=mate engine-into-app` adds its engine beside the other one.
APPDIR   := $(if $(STUB),build/stub,build)
# Include paths. PLATFLAGS: the system's own (src/win first on Windows).
# CFLAGS: win32hle and the Win32 runtime (and the core, which needs neither).
# CFLAGS16: the Win16 runtime and its games: pcrecomp's runtime/win16/cpu.h,
# with src/runtime/win16's own mem_layout.h in place of the lift's, so that
# nothing of a lift is needed to build them. GENFLAGS16: the lifted Win16
# code, with the lift's own headers.
PLATFLAGS :=
HLE_SRC  := $(filter-out %_selftest.c,$(wildcard $(HLE)/*.c))
# The host: the core (no guest memory: src/core, and each system's own
# src/mac or src/win), a runtime (src/runtime/win32 or win16), and the game.
CORE_SRC := $(wildcard src/core/*.c)
RT_WIN32_SRC := $(wildcard src/runtime/win32/*.c)
RT_WIN16_SRC := $(wildcard src/runtime/win16/*.c)
GAME_SRC := $(wildcard src/games/$(GAME)/*.c)
PLAT_SRC :=
ifneq (,$(findstring MINGW,$(UNAME)))
# Windows, in an MSYS2 UCRT64 shell (docs/briefs/05). win32hle is written for
# POSIX: src/win goes first on the include path and supplies what MinGW lacks
# (src/win/compat_win.h says how). Its sockets file is left out; the game has
# no network. SDL is linked without SDL2main: main() is the program's own, and
# it stays a console program so what it prints can be read.
EXE      := .exe
PLATFLAGS := -Isrc/win -D_FILE_OFFSET_BITS=64 -DSDL_MAIN_HANDLED
HLE_SRC  := $(filter-out %/wsock32.c,$(HLE_SRC))
PLAT_SRC += $(wildcard src/win/*.c)
LIBS     := -lSDL2_ttf -lSDL2 -lwinmm -lshell32 -lpthread -lm
else
EXE      :=
LIBS     := $(shell pkg-config --libs sdl2 SDL2_ttf) -lpthread -lm
ifeq ($(UNAME),Darwin)
# src/mac: the print dialog (Objective-C).
PLAT_SRC += $(wildcard src/mac/*.m)
LIBS     += -framework AudioToolbox -framework CoreFoundation -framework AppKit -framework PDFKit
else ifneq ($(FLUIDSYNTH),0)
# Linux: the MIDI music on FluidSynth (src/core/midi.c), when it is installed.
# Without it (or with FLUIDSYNTH=0) the program builds and the music is silent.
ifneq (,$(shell pkg-config --exists fluidsynth && echo yes))
PLATFLAGS += -DHAVE_FLUIDSYNTH $(shell pkg-config --cflags fluidsynth)
LIBS     += $(shell pkg-config --libs fluidsynth)
endif
endif
endif
CFLAGS   := $(PLATFLAGS) $(DEFS) -I$(PCRECOMP)/runtime/recomp32 -I$(HLE) -Isrc/core -Isrc/runtime/win32 -I$(B)/gen $(SDL)
CFLAGS16 := $(PLATFLAGS) -Isrc/runtime/win16 -I$(PCRECOMP)/runtime/win16 -Isrc/core $(SDL)
GENFLAGS16 := $(PLATFLAGS) -I$(B)/gen/runtime -I$(PCRECOMP)/runtime/win16
ifeq ($(GAME),euro)
BIN      := $(B)/madeline$(EXE)
else
BIN      := $(B)/madeline-$(GAME)$(EXE)
endif
# Every host source of every runtime and game, for lint.
WIN16_HOST_SRC := $(RT_WIN16_SRC) $(wildcard src/games/mate/*.c)
WIN32_HOST_SRC := $(CORE_SRC) $(RT_WIN32_SRC) $(wildcard src/games/euro/*.c) $(PLAT_SRC)
HOST_SRC := $(WIN32_HOST_SRC) $(WIN16_HOST_SRC)

CORE_OBJ := $(patsubst src/core/%.c,$(B)/obj/core/%.o,$(CORE_SRC))
PLAT_OBJ := $(patsubst src/%.m,$(B)/obj/%.o,$(patsubst src/%.c,$(B)/obj/%.o,$(PLAT_SRC)))
GAME_OBJ := $(patsubst src/games/$(GAME)/%.c,$(B)/obj/game-$(GAME)/%.o,$(GAME_SRC))
ifeq ($(RUNTIME),win32)
HLE_OBJ  := $(patsubst $(HLE)/%.c,$(B)/obj/hle/%.o,$(HLE_SRC))
RT_OBJ   := $(patsubst src/runtime/win32/%.c,$(B)/obj/rt-win32/%.o,$(RT_WIN32_SRC))
GEN_OBJ  := $(B)/obj/gen/recomp_0000.o $(B)/obj/gen/recomp_dispatch.o $(B)/obj/gen/lift_id.o
GAME_CFLAGS := $(CFLAGS)
else
# The Win16 runtime takes only the SDL presenter of win32hle (screen.o: the
# window, scaling, F11/F12, input as messages); src/runtime/win16/screen16.c
# answers what it asks of a runtime. The lift's file list is written by the
# lift (gen/files.mk), and make reads it again once it is there.
HLE_OBJ  := $(B)/obj/hle/screen.o
RT_OBJ   := $(patsubst src/runtime/win16/%.c,$(B)/obj/rt-win16/%.o,$(RT_WIN16_SRC))
GEN16_SRC :=
ifeq (,$(filter clean lint test extract,$(MAKECMDGOALS)))
-include $(B)/gen/files.mk
endif
GEN_OBJ  := $(patsubst %.c,$(B)/obj/gen16/%.o,$(GEN16_SRC)) $(B)/obj/gen16/lift_id.o
GAME_CFLAGS := $(CFLAGS16)
endif
SRC_OBJ  := $(CORE_OBJ) $(PLAT_OBJ) $(RT_OBJ) $(GAME_OBJ)

all: $(BIN)

$(BIN): $(HLE_OBJ) $(SRC_OBJ) $(GEN_OBJ)
	$(CC) -o $@ $^ $(LIBS)

$(B)/obj/hle/%.o: $(HLE)/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) $(WARN) $(CFLAGS) -c $< -o $@
$(B)/obj/core/%.o: src/core/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall $(CFLAGS) -c $< -o $@
$(B)/obj/rt-win32/%.o: src/runtime/win32/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall $(CFLAGS) -c $< -o $@
$(B)/obj/rt-win16/%.o: src/runtime/win16/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall $(CFLAGS16) -c $< -o $@
$(B)/obj/game-$(GAME)/%.o: src/games/$(GAME)/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall $(GAME_CFLAGS) -c $< -o $@
$(B)/obj/win/%.o: src/win/%.c
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall $(CFLAGS) -c $< -o $@
$(B)/obj/mac/%.o: src/mac/%.m
	@mkdir -p $(@D)
	$(CC) $(OPT) -Wall -fobjc-arc -c $< -o $@
$(B)/obj/gen/%.o: $(B)/gen/%.c
	@mkdir -p $(@D)
	$(CC) $(GENOPT) -w $(CFLAGS) -include $(B)/gen/recomp_funcs.h -c $< -o $@
$(B)/obj/gen16/%.o: $(B)/gen/%.c $(B)/gen/files.mk
	@mkdir -p $(@D)
	$(CC) $(GENOPT) -w $(GENFLAGS16) -c $< -o $@

# The lifted C is made from the player's own EXE; it is never committed.
# lift_id.c records which EXE that was (its POSIX cksum and size). It is
# rewritten only when the disc's EXE is a different file, which is what makes
# a different disc lift again; the engine checks it against the disc it is
# started with (src/runtime/win32/host32.c, src/runtime/win16/host16.c),
# since code lifted from one build cannot run another's data. It is linked,
# not included, so that a release can link a host it carries already built to
# a lift made on the player's machine (kit/madeline_kit.py writes the same file).
ifdef STUB
ifeq ($(RUNTIME),win32)
$(B)/gen/recomp_0000.c:
	@mkdir -p $(B)/gen
	@printf '#pragma once\n' > $(B)/gen/recomp_funcs.h
	@printf '#include "recomp_types.h"\nconst recomp_dispatch_entry_t recomp_dispatch_table[] = { { 0, 0 } };\nconst uint32_t recomp_dispatch_count = 0;\n' > $(B)/gen/recomp_dispatch.c
	@printf '/* no game: an empty lift (make STUB=1) */\ntypedef int no_lift;\n' > $@
$(B)/gen/recomp_dispatch.c: $(B)/gen/recomp_0000.c
else
# An empty Win16 lift: no segments, no functions, no entry point.
$(B)/gen/files.mk:
	@mkdir -p $(B)/gen/src $(B)/gen/runtime
	@printf '/* no game: an empty lift (make GAME=$(GAME) STUB=1) */\n#include <stdint.h>\nstruct CPU;\nint recomp_dispatch_lookup(struct CPU *cpu, uint16_t seg, uint16_t off) { (void)cpu; (void)seg; (void)off; return 0; }\n' > $(B)/gen/src/_dispatch.c
	@printf '#include <stdint.h>\ntypedef struct { uint16_t number, flags; uint32_t file_off, file_len, min_alloc; } madeline_ne_seg_t;\nconst madeline_ne_seg_t madeline_ne_segs[1] = { { 0, 0, 0, 0, 0 } };\nconst uint32_t madeline_ne_seg_count = 0u, madeline_ne_guard_base = 0u;\nconst uint16_t madeline_ne_entry_cs = 0, madeline_ne_entry_ip = 0, madeline_ne_dgroup = 0, madeline_ne_entry_sp = 0;\nconst uint16_t madeline_ne_heap_size = 0, madeline_ne_stack_size = 0;\n' > $(B)/gen/win16_entry.c
	@printf 'GEN16_SRC := src/_dispatch.c win16_entry.c\n' > $@
endif
$(B)/gen/lift_id.c:
	@mkdir -p $(B)/gen
	@printf '#include <stdint.h>\nconst uint32_t madeline_lift_cksum = 0u, madeline_lift_size = 0u;\n' > $@
else
$(B)/gen/lift_id.c: $(LIFT_EXE) FORCE
	@mkdir -p $(B)/gen
	@cksum < "$(LIFT_EXE)" | awk '{ printf "#include <stdint.h>\nconst uint32_t madeline_lift_cksum = %su, madeline_lift_size = %su;\n", $$1, $$2 }' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
ifeq ($(RUNTIME),win32)
build/gen/recomp_0000.c: build/gen/lift_id.c
	scripts/lift.sh "$(CD)"
build/gen/recomp_dispatch.c: build/gen/recomp_0000.c
else
# scripts/lift_mate.sh: offline (src/runtime/win16/win16_imports.json names the ordinals).
$(B)/gen/files.mk: $(B)/gen/lift_id.c scripts/lift_mate.sh scripts/ne_entry.py src/runtime/win16/win16_imports.json
	scripts/lift_mate.sh "$(CD)" $(B)/gen
	@printf 'GEN16_SRC := %s\n' "$$(cd $(B)/gen && ls src/*.c win16_entry.c | tr '\n' ' ')" > $@
endif
endif
$(SRC_OBJ): src/core/core.h
ifeq ($(RUNTIME),win32)
# Every generated object is compiled with the lift's recomp_funcs.h, which the lift writes.
$(B)/obj/gen/lift_id.o: $(B)/gen/recomp_0000.c
$(RT_OBJ) $(GAME_OBJ): src/runtime/win32/win32_rt.h
else
$(RT_OBJ) $(GAME_OBJ): src/runtime/win16/win16_rt.h src/runtime/win16/mem_layout.h
endif
FORCE:
lift:
ifeq ($(RUNTIME),win32)
	scripts/lift.sh "$(CD)"
else
	scripts/lift_mate.sh "$(CD)" $(B)/gen
endif
$(LIFT_EXE):
	@echo "No game found in $(CD). Unpack your own disc first:"; echo "  make extract ISO=/path/to/your.iso"; exit 1
extract:
	scripts/extract_iso.sh "$(ISO)" $(CD)
run: $(BIN)
	$(BIN) "$(CD)"

# make lint: the checks every change is held to, with no game needed. The
# host's C (both runtimes and every game, each with its own include paths)
# must build without a warning (-Wformat-truncation is off: its snprintf
# calls cut to size on purpose); clang-tidy runs the bug finders in
# .clang-tidy; shellcheck reads the scripts, ruff the Python. Each platform
# also lints its own launcher (LAUNCHER_LINT, below). A tool that is not
# installed is skipped with a note, unless LINT_STRICT=1 (CI).
LINT_WARN  := -Wall -Wextra -Werror -Wno-unknown-warning-option -Wno-format-truncation
TIDY       ?= clang-tidy
SHELLCHECK ?= shellcheck
RUFF       ?= ruff
have = command -v $(1) >/dev/null 2>&1 || { [ -z "$(LINT_STRICT)" ] && echo "lint: $(1) is not installed, skipped" && exit 0; echo "lint: $(1) is not installed" >&2; exit 1; }
lint:
	@for f in $(WIN32_HOST_SRC); do case $$f in *.m) arc=-fobjc-arc ;; *) arc= ;; esac; \
	  $(CC) -fsyntax-only $(LINT_WARN) $(CFLAGS) $$arc $$f || exit 1; done; \
	for f in $(WIN16_HOST_SRC); do $(CC) -fsyntax-only $(LINT_WARN) $(CFLAGS16) $$f || exit 1; done; echo "lint: host C ok"
	$(LAUNCHER_LINT)
	$(LAUNCHER_LINT2)
	@$(call have,$(TIDY)); $(TIDY) --quiet $(filter %.c,$(WIN32_HOST_SRC)) -- $(CFLAGS) && \
	  $(TIDY) --quiet $(WIN16_HOST_SRC) -- $(CFLAGS16) && echo "lint: clang-tidy ok"
	@$(call have,$(SHELLCHECK)); $(SHELLCHECK) -x $(wildcard scripts/*.sh scripts/package/*.sh tests/*.sh) && echo "lint: shellcheck ok"
	@$(call have,$(RUFF)); $(RUFF) check $(wildcard kit tests scripts/*.py) && echo "lint: ruff ok"

# make test: the kit's tests, the stub engine's start and its agreement with
# the kit, and (with the game here) a boot to the main menu. tests/run.sh says more.
test:
	tests/run.sh

ifneq (,$(findstring MINGW,$(UNAME)))
# The launcher (Windows): a Win32 window for the settings and a Play button
# (launcher/win), put in a folder with the engine and the DLLs the engine
# needs, so it starts from Explorer. SDL2 there is sdl2-compat, which loads
# SDL3.dll by name at run time: ldd does not show it, so it is named here.
# The folder holds the lift of the player's own game: do not hand it on.
APP      := $(APPDIR)/The Little Girl in the Yellow Hat
APPEXE   := The Little Girl in the Yellow Hat.exe
build/obj/launcher_res.o: launcher/win/launcher.rc launcher/win/launcher.manifest
	@mkdir -p $(@D)
	windres -I launcher/win $< -o $@
LAUNCHER_LINT = @$(CC) -fsyntax-only $(LINT_WARN) -municode launcher/win/launcher.c && echo "lint: launcher ok"
build/launcher.exe: launcher/win/launcher.c build/obj/launcher_res.o
	$(CC) -O2 -Wall -municode -mwindows -static -o $@ $^ -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -lmsimg32
# Files are copied over an existing folder rather than the folder being replaced:
# the launcher runs `make engine-into-app` when a disc needs its engine built.
app: $(BIN) build/launcher.exe
	@mkdir -p "$(APP)"
	cp $(BIN) "$(APP)/"
	cp games/catalog.json "$(APP)/catalog.json"
	cp build/launcher.exe "$(APP)/$(APPEXE)"
	@ldd $(BIN) "$$MINGW_PREFIX/bin/SDL3.dll" | awk -v p="$$MINGW_PREFIX/" 'index($$3, p) == 1 { print $$3 }' | sort -u | while read -r f; do cp "$$f" "$(APP)/"; done
	@cp "$$MINGW_PREFIX/bin/SDL3.dll" "$(APP)/"
	@cygpath -m "$$(pwd)" > "$(APP)/source-root.txt"
	@cygpath -m / > "$(APP)/msys-root.txt"
	@echo "built $(APP)/$(APPEXE)"
engine-into-app: $(BIN)
	@mkdir -p "$(APP)"
	cp $(BIN) "$(APP)/"
	cp games/catalog.json "$(APP)/catalog.json"
launch: app
	"$(APP)/$(APPEXE)" &
else ifeq ($(UNAME),Darwin)
# The launcher (macOS): a SwiftUI window for the settings and a Play button,
# wrapped with the engine as an app. The app holds the lift of the player's
# own game, so it is for the machine it was built on: do not hand it on.
APP      := $(APPDIR)/The Little Girl in the Yellow Hat.app
SWIFTC   ?= swiftc
LAUNCHER_SWIFT := $(filter-out launcher/make_icon.swift,$(wildcard launcher/*.swift))
LAUNCHER_LINT = @$(SWIFTC) -typecheck -warnings-as-errors -parse-as-library -target $(shell uname -m)-apple-macos13.0 $(LAUNCHER_SWIFT) && echo "lint: launcher ok"
build/launcher: $(LAUNCHER_SWIFT)
	@mkdir -p build
	$(SWIFTC) -O -parse-as-library -target $(shell uname -m)-apple-macos13.0 $^ -o $@
# The icon is drawn by a script (launcher/make_icon.swift), then cut to the sizes macOS wants.
build/AppIcon.icns: launcher/make_icon.swift
	@mkdir -p build/AppIcon.iconset
	swift launcher/make_icon.swift build/icon-1024.png
	@for s in 16 32 128 256 512; do \
	  sips -z $$s $$s build/icon-1024.png --out build/AppIcon.iconset/icon_$${s}x$${s}.png >/dev/null; \
	  d=$$((s * 2)); sips -z $$d $$d build/icon-1024.png --out build/AppIcon.iconset/icon_$${s}x$${s}@2x.png >/dev/null; \
	done
	iconutil -c icns build/AppIcon.iconset -o $@
# Files are copied over an existing app rather than the app being replaced:
# the launcher runs `make engine-into-app` on itself when a disc needs its engine built.
app: $(BIN) build/launcher build/AppIcon.icns launcher/Info.plist
	@mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp launcher/Info.plist "$(APP)/Contents/Info.plist"
	cp build/AppIcon.icns "$(APP)/Contents/Resources/AppIcon.icns"
	cp games/catalog.json "$(APP)/Contents/Resources/catalog.json"
	cp build/launcher $(BIN) "$(APP)/Contents/MacOS/"
	@pwd > "$(APP)/Contents/Resources/source-root"
	@touch "$(APP)"
	@echo "built $(APP)"
engine-into-app: $(BIN)
	@mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	cp $(BIN) "$(APP)/Contents/MacOS/"
	cp games/catalog.json "$(APP)/Contents/Resources/catalog.json"
launch: app
	open "$(APP)"
else
# The launcher (Linux): a GTK 4 window for the settings and a Play button
# (launcher/linux), in a folder with the engine, as on Windows. The folder
# holds the lift of the player's own game: do not hand it on.
APP      := $(APPDIR)/app
LAUNCHER := the-little-girl-in-the-yellow-hat
APP_ID   := io.github.prasys.YellowHat
APPS     := $(or $(XDG_DATA_HOME),$(HOME)/.local/share)
LAUNCHER_LINT = @$(CC) -fsyntax-only $(LINT_WARN) -Isrc -Isrc/core $(shell pkg-config --cflags gtk4) launcher/linux/launcher.c && echo "lint: launcher ok"
LAUNCHER_LINT2 = @$(call have,$(TIDY)); $(TIDY) --quiet launcher/linux/launcher.c -- -Isrc -Isrc/core $(shell pkg-config --cflags gtk4) && echo "lint: clang-tidy (launcher) ok"
build/launcher-linux: launcher/linux/launcher.c src/core/soundfonts.h
	@mkdir -p build
	$(CC) -O2 -Wall -Isrc -Isrc/core $(shell pkg-config --cflags gtk4) -o $@ $< $(shell pkg-config --libs gtk4)
# Files are copied over an existing folder rather than the folder being replaced:
# the launcher runs `make engine-into-app` when a disc needs its engine built.
app: $(BIN) build/launcher-linux
	@mkdir -p "$(APP)"
	cp $(BIN) "$(APP)/"
	cp games/catalog.json "$(APP)/catalog.json"
	cp build/launcher-linux "$(APP)/$(LAUNCHER).new" && mv -f "$(APP)/$(LAUNCHER).new" "$(APP)/$(LAUNCHER)"   # a renamed file can replace a running one
	@pwd > "$(APP)/source-root.txt"
	@echo "built $(APP)/$(LAUNCHER)"
engine-into-app: $(BIN)
	@mkdir -p "$(APP)"
	cp $(BIN) "$(APP)/"
	cp games/catalog.json "$(APP)/catalog.json"
launch: app
	"$(APP)/$(LAUNCHER)" &
# `make desktop` puts the launcher in the desktop's menu, for this user only.
# The entry, the icon and the windows (the launcher's and, through it, the
# engine's) share one name, so a Wayland desktop shows them under the hat.
# Remove it with `make undesktop`.
desktop: app
	@mkdir -p "$(APPS)/applications" "$(APPS)/icons/hicolor/scalable/apps"
	cp launcher/icon.svg "$(APPS)/icons/hicolor/scalable/apps/$(APP_ID).svg"
	@printf '[Desktop Entry]\nType=Application\nName=The Little Girl in the Yellow Hat\nGenericName=Madeline'"'"'s games\nComment=Madeline: European Adventures (1996) and The Magnificent Puppet Show (1995), from your own discs\nExec="%s" %%f\nIcon=$(APP_ID)\nTerminal=false\nCategories=Game;KidsGame;\nStartupWMClass=$(APP_ID)\nStartupNotify=true\n' \
	  "$(abspath $(APP))/$(LAUNCHER)" > "$(APPS)/applications/$(APP_ID).desktop"
	@rm -f "$(APPS)/applications/madeline.desktop" "$(APPS)/icons/hicolor/scalable/apps/madeline.svg"
	@echo "added $(APPS)/applications/$(APP_ID).desktop"
undesktop:
	rm -f "$(APPS)/applications/$(APP_ID).desktop" "$(APPS)/icons/hicolor/scalable/apps/$(APP_ID).svg" \
	  "$(APPS)/applications/madeline.desktop" "$(APPS)/icons/hicolor/scalable/apps/madeline.svg"
endif
clean:
	rm -rf build
.PHONY: all lift extract run lint test app engine-into-app launch desktop undesktop clean FORCE

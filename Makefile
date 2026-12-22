# Virtua Fighter 2 (Model 2A) recomp: the SDL3 game (build/bin/vf2) and headless tools.
# Mac: brew install sdl3 freetype.
# ROM-derived data lives in build/ and is never committed.
# The downloads: tools/mac/package.sh, tools/win/build.sh (MinGW-w64), tools/deck/build.sh (Steam
# Runtime container), each into build/ with tools/release/licenses.sh's LICENSES.txt.
CXX ?= clang++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function
CXXFLAGS += -Isrc/core/shim_include $(EXTRA_CFLAGS)
LDLIBS ?= -lz
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl3 2>/dev/null || echo -I/opt/homebrew/include)
SDL_LIBS ?= $(shell pkg-config --libs sdl3 2>/dev/null || echo -L/opt/homebrew/lib -lSDL3)
FT_CFLAGS ?= $(shell pkg-config --cflags freetype2 2>/dev/null || echo -I/opt/homebrew/include/freetype2)
FT_LIBS ?= $(shell pkg-config --libs freetype2 2>/dev/null || echo -L/opt/homebrew/lib -lfreetype)

OBJ ?= build/obj
BIN ?= build/bin
objs = $(patsubst %.cpp,$(OBJ)/%.o,$(1))
all: $(BIN)/vf2 $(BIN)/vf2romset $(BIN)/vf2run $(BIN)/vf2dis $(BIN)/vf2thunks

# the version and date shown in the menu: the git tag (or tag-commits-hash between releases, or
# the commit) and the date of the last commit. Builds without git are handed them in the
# environment. Rewritten only when they change, so main is rebuilt for a new version only.
VF2_VERSION ?= $(shell git describe --tags --always 2>/dev/null || echo dev)
VF2_DATE ?= $(shell git log -1 --format=%cd --date=format:'%b %-d %Y' 2>/dev/null)
# (the commit too: what a GPU failure is remembered by, src/host/main.cpp's BUILD)
VF2_COMMIT ?= $(shell git rev-parse --short HEAD 2>/dev/null)
# and the lobby the room codes use (VF3's, shared: vf3-recomp/tools/lobby): its https address, .lobby-url's (one line, kept out of git) if unset or
# empty, "none" for none
ifeq ($(strip $(VF_LOBBY_URL)),)
VF_LOBBY_URL := $(strip $(shell cat .lobby-url 2>/dev/null))
endif
ifeq ($(VF_LOBBY_URL),none)
VF_LOBBY_URL :=
endif
$(OBJ)/version.h: FORCE
	@mkdir -p $(OBJ)
	@printf '#define VF2_VERSION "%s"\n#define VF2_DATE "%s"\n#define VF2_COMMIT "%s"\n#define VF_LOBBY_URL "%s"\n' "$(VF2_VERSION)" "$(VF2_DATE)" "$(VF2_COMMIT)" "$(VF_LOBBY_URL)" > $@.tmp
	@cmp -s $@.tmp $@ && rm -f $@.tmp || mv $@.tmp $@
FORCE:

# MAME's i960 core and disassembler (third_party/mame), on our shim, with the recompiled code's
# runtime (src/rec: the code found with the address map, src/rec/vf2_map.cpp, made native at start-up)
CORE = third_party/mame/i960/i960.cpp third_party/mame/i960/i960dis.cpp src/core/mame_shim.cpp src/core/mb86233.cpp \
	src/core/i960_device.cpp src/rec/i960_rec.cpp src/rec/i960_analyse.cpp src/rec/i960_native.cpp src/rec/vf2_map.cpp
MACHINE = src/machine/model2a.cpp src/machine/random_fighter.cpp src/machine/hud_names.cpp src/machine/model2_video.cpp src/machine/model2_smooth.cpp src/machine/scsp.cpp src/machine/scspdsp.cpp
# MAME's 68000 (the sound board's CPU): the generated instruction handlers, unchanged
M68000 = third_party/mame/m68000/m68000.cpp third_party/mame/m68000/m68000-decode.cpp \
	third_party/mame/m68000/m68000-sdf.cpp third_party/mame/m68000/m68000-sdp.cpp
HOST = src/host/romset.cpp src/host/input_script.cpp
# Netplay (src/net, VF3's, kept the same in all three): the game's Online play
NET_SRC = src/net/session.cpp src/net/link.cpp src/net/room_link.cpp src/net/stun.cpp src/net/http.cpp src/net/watch.cpp


# SLJIT (BSD-2): the native code made at start-up. C, built by the C++ compiler's driver (-x c), so
# that the builds that set only CXX (a cross-compiler, -arch) build it for the same target.
SLJIT_OBJ = $(OBJ)/third_party/sljit/sljitLir.o
$(SLJIT_OBJ): third_party/sljit/sljitLir.c
	@mkdir -p $(dir $@)
	$(CXX) -x c -O2 -w -DSLJIT_CONFIG_AUTO=1 -c $< -o $@

$(OBJ)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# The renderer's float arithmetic: clang on Apple silicon fuses a * b + c into one rounding (fused
# multiply-add), as MAME built there does (the reference pictures); x86-64 builds can't without
# requiring a CPU with FMA, so they round twice, as MAME built for x86-64 does, and a few texels a
# frame differ from the Apple silicon reference (everything else is the same: CPU, RAM, sound).
# RENDER_FLAGS="-mfma" (clang) or "-mfma -ffp-contract=fast" (GCC) gives an x86-64 build the
# reference's pictures exactly, for checking; it then needs FMA (Intel 2013 Haswell, AMD 2012 on).
$(OBJ)/src/machine/model2_video.o $(OBJ)/src/machine/model2_smooth.o: CXXFLAGS += $(RENDER_FLAGS)

# The game's own float arithmetic (the i960's floating point in the interpreter and the native code's
# helpers, the TGP's ALU, the board): one rounding an operation on every machine, so that two in a
# netplay match (an Apple silicon Mac's clang would fuse a * b + c, an x86-64 PC can't) run the
# same game. Not the renderer's (the picture's alone, above). Cheats' random fighters' too: their colours are in the
# game's tables (online, both sides make them from the match's seed)
GAME_FLAGS = -ffp-contract=off
$(call objs,$(CORE) src/machine/model2a.cpp src/machine/random_fighter.cpp): CXXFLAGS += $(GAME_FLAGS)

# RmlUi (MIT, third_party/rmlui): the in-game menu. Its core and the SDL backend, built with FreeType.
RML_SRC = $(wildcard third_party/rmlui/Source/Core/*.cpp third_party/rmlui/Source/Core/*/*.cpp) \
	third_party/rmlui/Backends/RmlUi_Platform_SDL.cpp third_party/rmlui/Backends/RmlUi_Renderer_SDL.cpp
RML_CFLAGS = -DRMLUI_STATIC_LIB -DRMLUI_FONT_ENGINE_FREETYPE -DRMLUI_SDL_VERSION_MAJOR=3 -Ithird_party/rmlui/Include -Ithird_party/rmlui/Backends
$(OBJ)/third_party/rmlui/%.o: CXXFLAGS += $(RML_CFLAGS) $(FT_CFLAGS) $(SDL_CFLAGS) -w
$(OBJ)/src/host/main.o $(OBJ)/src/host/menu.o $(OBJ)/src/host/online.o $(OBJ)/src/host/online_room.o $(OBJ)/src/host/i18n.o $(OBJ)/tools/langtest.o $(OBJ)/src/host/sysinfo.o $(OBJ)/src/host/d3d11_map.o $(OBJ)/src/host/customise.o: CXXFLAGS += $(SDL_CFLAGS) $(RML_CFLAGS)
$(OBJ)/src/host/main.o $(OBJ)/src/host/online.o: $(OBJ)/version.h
$(OBJ)/src/host/main.o $(OBJ)/src/host/online.o: CXXFLAGS += -I$(OBJ)

$(OBJ)/src/host/stb_image_impl.o: CXXFLAGS += -w

# No recompiled C++ in the game or the tools by default (src/rec/gen_none.cpp): it would be made
# from the ROM. `make rec` builds the C++ recompile (build/gen, from the player's roms/vf2.zip)
# into build/bin/vf2lock and build/bin/vf2run-rec, for the lockstep check.
GEN_NONE = src/rec/gen_none.cpp

# The 3D on the GPU in the game (src/gpu: Display > 3D renderer): SDL_GPU everywhere (Direct3D 12, Vulkan or
# Metal: gpu3d_sdlgpu.cpp, its shaders precompiled in gpu3d_shaders.h by tools/gpu/shaders.sh, MSL for Metal), on
# the device of SDL's gpu renderer, drawing straight into its textures (vf2-recomp#42, as VF1 Recomp's). The Mac had
# its own Metal code, gpu3d_metal.mm, on SDL's Metal renderer, where CRT colours, brightness and gamma can't run:
# GPU3D=metal builds it still. GPU3D=none: the CPU's 3D only.
GPU3D ?= sdlgpu
ifeq ($(GPU3D),metal)
GPU3D_OBJ = $(OBJ)/src/gpu/gpu3d_metal.o
GPU3D_LIBS = -framework Metal -framework Foundation -framework CoreVideo -framework QuartzCore
$(OBJ)/src/host/main.o: CXXFLAGS += -DVF2_GPU3D_METAL=1
endif
ifeq ($(GPU3D),sdlgpu)
GPU3D_OBJ = $(OBJ)/src/gpu/gpu3d_sdlgpu.o
$(OBJ)/src/gpu/gpu3d_sdlgpu.o: CXXFLAGS += $(SDL_CFLAGS)
$(OBJ)/src/host/main.o: CXXFLAGS += -DVF2_GPU3D_SDL=1
endif

# The ST-V board, for Virtua Fighter Kids (Game > Version, --game kids): src/stv and MAME's 68000, SCSP and SCU DSP in
# third_party/mame, copied as they are from the ST-V repo by tools/stv/sync.sh (the same tree in VF1 Recomp, for VF
# Remix). Built with the ST-V repo's own flags, not VF2's. The host's side: src/host/board.h (the board interface),
# stv_board.cpp (the ST-V board behind it) and kids.cpp (the host for it).
# What the two boards share, and what they keep apart (tools/stv/syms.sh lists every name both define):
# - MAME's 68000 (third_party/mame/m68000): one copy, built once as $(M68000) above with VF2's flags, for VF2's sound
#   board and the ST-V's. The ST-V tree's copy is VF2's (the same MAME files, byte for byte) with three getters and the
#   RESET instruction's line added to m68000.h; VF2 binds no line, so its 68000 runs as before. The framework stand-in
#   it compiles against (core/shim_include/emu.h) is the same file in both trees, so cpu_device is one class.
# - The 68000's shim functions (mame_fatal, logerror's switch, the formatter): VF2's src/core/mame_shim.cpp for both;
#   the ST-V tree's copy (src/stv/core/mame_shim.cpp) is the same but for VF2's i960 trap, which only the i960's own
#   thread sets, so it isn't built.
# - MAME's SCSP: VF2's own port (src/machine/scsp.*) and the ST-V's MAME 0.289 copy (third_party/mame/scsp) are both
#   scsp_device and SCSPDSP: the ST-V's three objects rename them (stv_scsp_device, stv_SCSPDSP), so each board has its
#   own and the linker never mixes them. The SCU DSP shim's cpu_device and device_t are renamed as in the ST-V repo.
STV = src/stv
STV_TP = third_party/mame
STV_SCSP = $(STV_TP)/scsp/scsp.cpp $(STV_TP)/scsp/scspdsp.cpp
STV_SCUDSP = $(STV_TP)/scudsp/scudsp.cpp
STV_SRC = $(STV)/emu/sched.cpp $(STV)/emu/screen.cpp $(STV)/sh2/sh2.cpp $(STV)/sh2/sh7604.cpp $(STV)/sh2/sh2_rec.cpp $(STV)/sh2/sh2_check.cpp $(STV)/sh2/stv_map.cpp $(STV)/machine/romset.cpp \
	$(STV)/machine/smpc.cpp $(STV)/machine/scu.cpp $(STV)/machine/eeprom93c46.cpp $(STV)/machine/stv.cpp $(STV)/machine/audiocpu.cpp \
	$(STV)/machine/scudsp_port.cpp $(STV)/video/vdp1.cpp $(STV)/video/frame.cpp $(STV)/machine/patches.cpp $(STV)/machine/widescreen.cpp \
	$(STV)/machine/parallax.cpp $(STV)/machine/vertex3d.cpp $(STV)/machine/fixes.cpp $(STV)/machine/attract_sound.cpp $(STV)/machine/arcade_settings.cpp $(STV)/machine/cheats.cpp $(STV)/sound/scsp_port.cpp \
	$(STV)/video/render.cpp $(STV)/video/vdp1_draw.cpp $(STV)/video/vdp2_draw.cpp \
	$(STV)/video/gpu/gpu_render.cpp $(STV)/video/gpu/gpu_vdp1.cpp $(STV)/video/gpu/gpu_vdp2.cpp \
	$(STV_SCSP) $(STV_SCUDSP)
STV_OBJ = $(call objs,$(STV_SRC))
STV_CXXFLAGS = -std=c++20 -O2 -g -Wall -Wno-unused-function $(EXTRA_CFLAGS)
$(STV_OBJ): CXXFLAGS = $(STV_CXXFLAGS)
$(OBJ)/$(STV)/sh2/sh2.o: CXXFLAGS += -Wno-unused-variable -Wno-unused-but-set-variable
# the ST-V's SH-2 recompiler (off unless STV_REC=1) makes its code with SLJIT, as VF2's own does
$(OBJ)/$(STV)/sh2/sh2_rec.o: CXXFLAGS += -DSLJIT_CONFIG_AUTO=1
$(OBJ)/$(STV)/machine/audiocpu.o: CXXFLAGS += -I$(STV)/core/shim_include -I$(STV_TP)/m68000
$(call objs,$(STV_SCSP)) $(OBJ)/$(STV)/sound/scsp_port.o: CXXFLAGS += -I$(STV)/sound/shim -I$(STV_TP)/scsp -Wno-unused-variable -Wno-unused-but-set-variable \
	-Dscsp_device=stv_scsp_device -DSCSPDSP=stv_SCSPDSP
$(call objs,$(STV_SCUDSP)) $(OBJ)/$(STV)/machine/scudsp_port.o: CXXFLAGS += -I$(STV)/machine/scudsp_shim -I$(STV_TP)/scudsp \
	-Dcpu_device=stv_scudsp_cpu_device -Ddevice_t=stv_scudsp_device_t
$(OBJ)/$(STV)/video/gpu/gpu_render.o: CXXFLAGS += $(SDL_CFLAGS)
KIDS_SRC = src/host/kids.cpp src/host/stv_board.cpp
KIDS_OBJ = $(call objs,$(KIDS_SRC)) $(STV_OBJ)
$(OBJ)/src/host/kids.o $(OBJ)/src/host/stv_board.o: CXXFLAGS += $(SDL_CFLAGS) $(RML_CFLAGS) -I$(OBJ)
$(OBJ)/src/host/kids.o: $(OBJ)/version.h
stv: $(STV_OBJ)
.PHONY: stv

$(BIN)/vf2: $(call objs,src/host/main.cpp src/host/menu.cpp src/host/online.cpp src/host/online_room.cpp src/host/i18n.cpp src/host/text.cpp src/host/links.cpp src/host/looks.cpp src/host/customise.cpp src/host/customise_preview.cpp src/host/look_preview.cpp src/host/vf2_netplay.cpp $(NET_SRC) src/host/sysinfo.cpp src/host/d3d11_map.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(RML_SRC)) $(KIDS_OBJ) $(SLJIT_OBJ) $(GPU3D_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS) $(FT_LIBS) $(GPU3D_LIBS)

$(BIN)/vf2romset: $(call objs,tools/vf2romset.cpp $(HOST))
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BIN)/vf2dis: $(call objs,tools/vf2dis.cpp $(HOST) $(CORE) $(GEN_NONE)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BIN)/vf2run: $(call objs,tools/vf2run.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# Netplay (src/net): rollback sessions and their links, nothing of the game's (the same files as VF1's and VF3's)
NET = src/net/session.cpp src/net/link.cpp src/net/room_link.cpp src/net/stun.cpp src/net/http.cpp src/net/watch.cpp

# nettest: the session on a simulated network with a stand-in game (no ROM)
$(BIN)/nettest: $(call objs,$(NET) tools/nettest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# watchsim: watching a match, simulated (no ROM): the players the same with 0, 1 or 50 watchers, each watcher's game theirs
$(BIN)/watchsim: $(call objs,$(NET) tools/watchsim.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# delaytest: Auto's input delay against simulated pings (full speed at any; raised and lowered as it should)
$(BIN)/delaytest: $(call objs,$(NET) tools/delaytest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# watchpace: a watcher's pace simulated (src/net/watch.h's Spectator: the players' frames at their pace, the uploads
# late, its sound queue as the game's): the frames held, how close together, the sound queue's least. No ROM, no network
$(BIN)/watchpace: $(call objs,$(NET) tools/watchpace.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ $(LDLIBS) -lpthread -o $@

# relaytest: a room match's way when the relay answers first: forwarders standing in for both ways, no servers
$(BIN)/relaytest: $(call objs,$(NET) tools/relaytest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# roomtest: room links against a TURN server on 127.0.0.1:3478 (coturn: tools/roomtest.cpp)
$(BIN)/roomtest: $(call objs,$(NET) tools/roomtest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# netfuzz: the session against a peer who sends anything, with AddressSanitizer and UBSan (its own objects)
$(BIN)/netfuzz: $(NET) tools/netfuzz.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer $^ -o $@ $(LDLIBS)

# wsfuzz: the WebSocket frame reader against anything a server could send, with AddressSanitizer and UBSan
$(BIN)/wsfuzz: src/net/http.cpp tools/wsfuzz.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer $^ -o $@ -lpthread

# snapfuzz: a watcher's snapshot loading against a hostile host's (spoilt real snapshots: vf2net --watch-snap --snap-out
# DIR), with AddressSanitizer and UBSan, its own objects (make snapfuzz: build/asan/bin/snapfuzz)
ASAN_FLAGS = -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function
snapfuzz:
	CXXFLAGS="$(ASAN_FLAGS)" $(MAKE) OBJ=build/asan/obj BIN=build/asan/bin build/asan/bin/snapfuzz
.PHONY: snapfuzz
# (the sound board's 68000, MAME's generated code, unchanged: without the sanitizers there, a gigabyte less and the same
# checks everywhere else)
ifeq ($(OBJ),build/asan/obj)
$(OBJ)/third_party/mame/m68000/%.o: CXXFLAGS = -std=c++20 -O1 -g0 -Isrc/core/shim_include
endif
$(BIN)/snapfuzz: $(call objs,tools/snapfuzz.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) -lpthread

# The rollback soak test (tools/vf2soak.cpp): two boards, one rolled back every frame, byte for byte the same
$(BIN)/vf2soak: $(call objs,tools/vf2soak.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2net: two boards, each with its own session, through a simulated network, checked against a straight run
$(BIN)/vf2net: $(call objs,tools/vf2net.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2random: Cheats' random fighters headless (a script's shots with each side's fighter and name; the seed book)
$(BIN)/vf2random: $(call objs,tools/vf2random.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2looks: Game > Customize's looks headless (the book's fighters byte for byte, a look's fight and save states, the
# preview's board, pictures)
$(BIN)/vf2looks: $(call objs,tools/vf2looks.cpp src/host/looks.cpp src/host/look_preview.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2moves: Game > Customize's Moves rows headless (every input in every situation: the moves each starts)
$(BIN)/vf2moves: $(call objs,tools/vf2moves.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2detect: the game's round counters and who's playing, from RAM (the netplay Score's places)
$(BIN)/vf2detect: $(call objs,tools/vf2detect.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# vf2soundonly: online play's sound board alone (model2a::set_sound_only) against the game's own
$(BIN)/vf2soundonly: $(call objs,tools/vf2soundonly.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# menutest: the Online pages as pictures, no ROM (a made-up one builds the board; SDL_VIDEO_DRIVER=offscreen)
$(OBJ)/tools/menutest.o: CXXFLAGS += $(SDL_CFLAGS) $(RML_CFLAGS)
$(BIN)/menutest: $(call objs,tools/menutest.cpp src/host/menu.cpp src/host/online.cpp src/host/online_room.cpp src/host/i18n.cpp src/host/text.cpp src/host/links.cpp src/host/looks.cpp src/host/customise.cpp src/host/vf2_netplay.cpp $(NET_SRC) $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(RML_SRC)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS) $(FT_LIBS)

# langtest: the strings' tables (src/host/lang): every ID in every language once, the same {places} as the English, each
# language's letters in the menus' fonts, the settings' language codes; no ROM, no window
$(BIN)/langtest: $(call objs,src/host/i18n.cpp src/host/text.cpp tools/langtest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(SDL_LIBS) $(FT_LIBS)
$(OBJ)/tools/langtest.o: CXXFLAGS += $(FT_CFLAGS)

# The data folder (src/host/data_folder.h, the same file in VF1-VF4): the program's (portable) or the user data folder,
# and what's brought over; datafoldertest, every case, in make test
$(BIN)/vf2: $(OBJ)/src/host/data_folder.o
$(OBJ)/src/host/data_folder.o $(OBJ)/tools/datafoldertest.o: CXXFLAGS += $(SDL_CFLAGS)
$(BIN)/datafoldertest: $(call objs,src/host/data_folder.cpp tools/datafoldertest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(SDL_LIBS) $(LDLIBS) -lpthread
test: datafolder-test
datafolder-test: $(BIN)/datafoldertest
	$(BIN)/datafoldertest
.PHONY: datafolder-test
# which player holds which pad as pads come and go (src/host/pad_seats.h)
$(BIN)/padseatstest: tools/padseatstest.cpp src/host/pad_seats.h
	@mkdir -p $(BIN)
	$(CXX) -std=c++20 -O1 -o $@ $<
test: padseats-test
padseats-test: $(BIN)/padseatstest
	$(BIN)/padseatstest
.PHONY: padseats-test

# shadertest: the CRT colours shader's DXIL inputs named as SDL's GPU renderer's vertex shader gives them (Direct3D 12)
$(BIN)/shadertest: $(call objs,tools/shadertest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)
$(OBJ)/tools/shadertest.o: CXXFLAGS += $(SDL_CFLAGS)

# updatetest: the update check's versions compared and GitHub's answers read (src/host/update_check.h); no network
$(BIN)/updatetest: $(call objs,tools/updatetest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) -lpthread

# lanhinttest: Quick Match's same-network hint (src/net/room_link.h): round trip, another network's public address refused
$(BIN)/lanhinttest: $(call objs,$(NET) tools/lanhinttest.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# lookstest: Game > Customize's share codes and looks.ini (src/host/looks.h): round trips, typos, other games' codes; no ROM
$(BIN)/lookstest: $(call objs,tools/lookstest.cpp src/host/looks.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@

# The menus' tests: `make tests` builds them (they aren't part of `make`: menutest is a desktop's, with sockets of its
# own), `make test` builds and runs them: langtest, updatetest (the update check's versions and answers), then
# menutest in English into build/menutest. Build them with this before any run of theirs: a menutest left from before a
# change tests the menu as it was (tools/langcheck.py stops on one older than what it's built from).
tests: $(BIN)/shadertest $(BIN)/langtest $(BIN)/menutest $(BIN)/updatetest $(BIN)/lookstest $(BIN)/lanhinttest
test: tests
	$(BIN)/shadertest
	$(BIN)/langtest
	$(BIN)/updatetest
	$(BIN)/lookstest
	$(BIN)/lanhinttest
	SDL_VIDEO_DRIVER=offscreen $(BIN)/menutest build/menutest
.PHONY: tests test

clean:
	rm -rf $(OBJ) $(BIN)

.PHONY: all clean FORCE
-include $(shell find $(OBJ) -name '*.d' 2>/dev/null)

$(BIN)/vf2thunks: $(call objs,tools/vf2thunks.cpp $(HOST))
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

# ---- the C++ recompile (ROM-derived: build/gen only, never committed) ----
$(BIN)/vf2recomp: $(call objs,tools/recomp/vf2recomp.cpp src/rec/i960_analyse.cpp src/core/mame_shim.cpp $(HOST))
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

build/gen/vf2_rec.cpp: $(BIN)/vf2recomp src/rec/vf2_map.cpp roms/vf2.zip
	@mkdir -p $(dir $@)
	$(BIN)/vf2recomp roms/vf2.zip cpp src/rec/vf2_map.cpp $@

# The address map, from coverage runs (vf2run --cov build/cov/c_NAME.txt ...): `make map` after new ones
map: $(BIN)/vf2recomp
	$(BIN)/vf2recomp roms/vf2.zip map src/rec/vf2_map.cpp build/cov/c_*.txt

# (clang only: the functions go on to each other with guaranteed tail calls)
$(OBJ)/build/gen/vf2_rec.o: build/gen/vf2_rec.cpp src/rec/i960_gen.h src/rec/i960_ops.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -O2 -ffp-contract=off -Isrc/rec -MMD -MP -c $< -o $@

$(BIN)/vf2lock: $(call objs,tools/vf2lock.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(M68000)) $(OBJ)/build/gen/vf2_rec.o $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

$(BIN)/vf2run-rec: $(call objs,tools/vf2run.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(M68000)) $(OBJ)/build/gen/vf2_rec.o $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

rec: $(BIN)/vf2lock $(BIN)/vf2run-rec
.PHONY: rec map

# ---- the twin-board checks of the pictures (tools/checks/README.txt) ----
CHECKS = onex spipe rdtest partscmp
$(BIN)/check-%: $(call objs,tools/checks/%.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)
checks: $(addprefix $(BIN)/check-,$(CHECKS))
.PHONY: checks

# ---- the 3D on the GPU (src/gpu) ----
# gpu3dcmp: the CPU's and the GPU's pictures of the same 3D compared, coverage and colour (tools/gpu3dcmp.cpp): Metal on a Mac, SDL_GPU elsewhere (SDL_VIDEODRIVER=offscreen without a display).
$(OBJ)/%.o: %.mm
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
ifeq ($(GPU3D),sdlgpu)
$(OBJ)/tools/gpu3dcmp.o: CXXFLAGS += $(SDL_CFLAGS) -DGPU3DCMP_SDLGPU=1
$(BIN)/gpu3dcmp: $(call objs,tools/gpu3dcmp.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000)) $(OBJ)/src/gpu/gpu3d_sdlgpu.o $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS)
else
$(BIN)/gpu3dcmp: $(call objs,tools/gpu3dcmp.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000)) $(OBJ)/src/gpu/gpu3d_metal.o $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) -framework Metal -framework Foundation -framework CoreVideo -framework QuartzCore
endif
.PHONY: gpu3dcmp
gpu3dcmp: $(BIN)/gpu3dcmp

# gpu3dbench: the same check from the made-up bench scene (tools/gpu3dbench.cpp), which needs no
# ROM: the pictures a driver draws can be judged on any machine, out of what gpu3dcmp needs.
ifeq ($(GPU3D),sdlgpu)
$(OBJ)/tools/gpu3dbench.o: CXXFLAGS += $(SDL_CFLAGS) -DGPU3DBENCH_SDLGPU=1
$(BIN)/gpu3dbench: $(call objs,tools/gpu3dbench.cpp src/machine/model2_video.cpp src/machine/model2_smooth.cpp src/core/mame_shim.cpp) $(OBJ)/src/gpu/gpu3d_sdlgpu.o
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS)
else
$(BIN)/gpu3dbench: $(call objs,tools/gpu3dbench.cpp src/machine/model2_video.cpp src/machine/model2_smooth.cpp src/core/mame_shim.cpp) $(OBJ)/src/gpu/gpu3d_metal.o
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) -framework Metal -framework Foundation -framework CoreVideo -framework QuartzCore
endif
.PHONY: gpu3dbench
gpu3dbench: $(BIN)/gpu3dbench

# touchcheck: the on-screen controls (src/host/touch_controls.h) on their own, with SDL's own finger
# events pressed, moved and lifted over them (tools/touchcheck.cpp), and the overlay drawn offscreen
# to a PNG to look at. No ROM, no game: SDL_VIDEODRIVER=offscreen without a display.
$(OBJ)/tools/touchcheck.o: CXXFLAGS += $(SDL_CFLAGS)
$(BIN)/touchcheck: $(call objs,tools/touchcheck.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS)
.PHONY: touchcheck
touchcheck: $(BIN)/touchcheck

# audiocheck: the host's audio path on its own (tools/audiocheck.cpp), which needs no ROM: the same
# SDL stream (44100 Hz 16-bit stereo), the same 1/57.52 s frames and the same queue of about 3.5
# frames, a tone to hear on the device, and what the device did with it (its own rate and buffer,
# whether it kept the wall clock's time, and a pause freezing the queue). SDL_AUDIODRIVER=disk or
# =dummy where there is no sound card; on a phone the game itself is the real check (VF2_PACE_LOG=1
# prints the queue every 60 frames).
$(OBJ)/tools/audiocheck.o: CXXFLAGS += $(SDL_CFLAGS)
$(BIN)/audiocheck: $(call objs,tools/audiocheck.cpp)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS) $(SDL_LIBS)
.PHONY: audiocheck
audiocheck: $(BIN)/audiocheck

# vf2watchsound: a late watcher's match sound after its catch-up against a from-the-start watcher's (join points swept)
$(BIN)/vf2watchsound: $(call objs,tools/vf2watchsound.cpp src/host/vf2_netplay.cpp src/host/looks.cpp src/host/stb_image_impl.cpp $(MACHINE) $(HOST) $(CORE) $(GEN_NONE) $(M68000) $(NET)) $(SLJIT_OBJ)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDLIBS)

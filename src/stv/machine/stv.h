// The ST-V board: memory map, devices, scanline timing, the SMPC's lines. Ours: MAME 0.289's stv.cpp/saturn_m.cpp
// (LGPL) were read as documentation of the board and of the reference's order of start, reset and timers; no code
// taken from them. The devices are ports of MAME's BSD ones (src/sh2, src/machine/smpc, scu, eeprom93c46, src/emu,
// and third_party/mame's 68000 and SCSP).
//
// Step 2, stage 2: the SH-2s, 68000, SCSP, SCU and its DSP, scheduler, screen timing, SMPC and EEPROM are real. VDP1
// walks its lists and keeps MAME's timing, but draws no pixels yet.
#pragma once
#include "../emu/sched.h"
#include "../emu/screen.h"
#include "../sh2/sh7604.h"
#include "../sh2/sh2_rec.h"
#include "../sound/scsp_port.h"
#include "../video/vdp1.h"
#include "audiocpu.h"
#include "eeprom93c46.h"
#include "scu.h"
#include "smpc.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace stv {

struct board;

// what one CPU sees: the board's map (MAME's stv_mem, with its mirrors) plus its own SH7604 registers
struct cpu_bus : sh2::bus
{
	board *b = nullptr;
	int which = 0;
	uint8_t read8(uint32_t a) override;
	uint16_t read16(uint32_t a) override;
	uint32_t read32(uint32_t a) override;
	void write8(uint32_t a, uint8_t d) override;
	void write16(uint32_t a, uint16_t d) override;
	void write32(uint32_t a, uint32_t d) override;
	int irq_vector(int line) override;
};

// what the 68000 sees: stv_state::sound_mem (the wait states are audiocpu's)
struct sound_bus : audiocpu::bus
{
	board *b = nullptr;
	uint16_t read(uint32_t a, uint16_t mem_mask) override;
	void write(uint32_t a, uint16_t data, uint16_t mem_mask) override;
};

enum class game { vfremix, vfkids };

struct board
{
	board(std::vector<uint8_t> bios, std::vector<uint8_t> cart, std::vector<uint8_t> eeprom, game g);
	void start();          // MAME's device start, in device order
	void reset();          // MAME's machine reset: devices in order, then the driver's machine_reset
	void run_slice() { sched.timeslice(); }

	uint32_t read(int c, uint32_t a, int size);
	void write(int c, uint32_t a, uint32_t data, int size);

	game which_game;
	std::vector<uint8_t> bios, cart, eeprom_default;
	std::vector<uint8_t> wram_l = std::vector<uint8_t>(0x100000), wram_h = std::vector<uint8_t>(0x100000);
	std::vector<uint8_t> vdp2_vram = std::vector<uint8_t>(0x80000), vdp2_cram = std::vector<uint8_t>(0x1000);
	std::vector<uint16_t> vdp2_regs = std::vector<uint16_t>(0x20000);
	std::vector<uint8_t> sound_ram = std::vector<uint8_t>(0x100000);
	std::vector<uint8_t> backupram = std::vector<uint8_t>(0x8000);
	std::vector<uint8_t> cache_ram[2] = { std::vector<uint8_t>(0x800), std::vector<uint8_t>(0x800) };

	emu::scheduler sched;
	emu::screen scr{ sched };
	cpu_bus bus[2];
	std::unique_ptr<sh2::sh7604> cpu[2];
	sound_bus sbus;
	audiocpu m68k{ sbus };
	scsp_port scsp{ sched, sound_ram, [this] { return machine_rand(); } };
	emu::timer *sound_update_timer = nullptr;   // sound_manager's 50 Hz stream update
	vdp1 v1{ sched, [this](uint64_t c) { return cpu[0]->cycles_to_attotime(c); } };
	std::unique_ptr<scudsp_port> scudsp = make_scudsp();
	std::unique_ptr<scu> scu_dev;
	std::unique_ptr<smpc> smpc_dev;
	eeprom93c46 eeprom{ sched };
	emu::timer *scantimer[2] = {};
	bool scan_first[2] = {};

	// VDP2 timing state (what MAME's saturn_v.cpp keeps for it)
	struct { int pal = 0, dotsel = 0, odd = 0, old_tvmd = -1, old_crmd = -1, h_count = 0, v_count = 0, exltfg = 0, exsyfg = 0; } vdp2;
	uint8_t system_output = 0, ioga_mode = 0, ioga_portg = 0;
	// the I/O gate array's input ports, active low (MAME's PORTA..PORTG): 0 P1, 1 P2, 2 system, 3 unused, 4 P3, 5 P4, 6 G
	uint8_t ports[7] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
	// MAME's ioport frame_update for these ports, run where it runs (emu::screen::on_frame_update): the host's wanted
	// state, except that a coin is ignored while the game holds its lockout (ioga_w 0x07: bit 2 clear locks coin 1,
	// bit 3 coin 2; MAME's coin_lockout option is on by default)
	void set_inputs(const uint8_t *want)
	{
		for (int i = 0; i < 7; i++) ports[i] = want[i];
		if (!(system_output & 0x04)) ports[2] |= 0x01;
		if (!(system_output & 0x08)) ports[2] |= 0x02;
	}
	int en_68k = 0;
	uint32_t scsp_last_line = 0;
	// running_machine::rand
	uint32_t rand_seed = 0x9d14abd7;
	uint32_t machine_rand() { rand_seed = 1664525 * rand_seed + 1013904223; return (rand_seed >> 16) | (rand_seed << 16); }
	uint64_t frame = 0;                       // VBLANK-in count (the reference's stvlog frame)
	// Board timing (docs/fixes.md): extra SH-2 cycles for each SH-2 read of sound RAM, which on the board goes through
	// the SCU's B-bus to the SCSP. 0 is MAME's model (no wait: the reference and the lockstep); the players use
	// SOUND_RAM_READ_WAIT. It changes the games' timing, so both sides of an online match must agree on it.
	static constexpr int SOUND_RAM_READ_WAIT = 50;
	int sound_ram_read_wait = 0;
	// what survives power-off (MAME's nvram files): the 93C46's 64 words, then backup RAM. Load after start() and
	// before reset(), where MAME reads its nvram; a wrong-sized file is refused and the defaults stay.
	std::vector<uint8_t> save_nvram() const;
	bool load_nvram(const std::vector<uint8_t> &d);
	// what a renderer needs for this frame (video/frame.h): call at the screen's frame update; needs v1.record on
	void capture(frame_packet &p, uint64_t frame_updates);
	std::function<void()> on_frame_end;
	// The host's Music and Effects volumes (0..1), as VF1, VF2 and VF3 Recomp have them; 1 and 1 (the default) is
	// the arcade's mix, MAME's sample for sample. Each voice the 68000 starts is tagged music or effects as it is
	// set up (voice_group, stv.cpp: how each game's sound program tells them apart), and the SCSP scales each
	// voice by its group's gain (docs/sound-split.md).
	void set_volumes(float music, float effects);
	int voice_group() const;   // the voice the 68000 is setting up: 0 music, 1 effects, -1 not a voice's start
	float volume[2] = { 1, 1 };
	// for tools: voices started per group, and those whose slot the tagger didn't see set up since its last voice
	uint64_t voices[2] = {}, voices_untagged = 0;
	uint32_t tagged = 0;       // slots tagged since their last voice started (bit per slot)
	// tools: each write to the SCSP's registers (cpu 0/1 = an SH-2, 2 = the 68000; word offset, data, mask)
	std::function<void(int, uint32_t, uint16_t, uint16_t)> scsp_watch;       // at VBLANK-in, before the SCU hears of it (the reference's stvlog::end_frame)

	// The SH-2 recompiler (src/sh2/sh2_rec.h, docs/step5-recomp.md): made at start() when rec_wanted (the apps set it)
	// or STV_REC=1 (the tools), never with STV_INTERP=1, and only if its start-up self-check passes (once a process);
	// else null and the interpreter runs as it always has. Both CPUs share it. rec_frame() at each VBLANK-in makes the
	// native code once the boot has copied the program in, checks it against WRAM-H, and makes it again when the
	// program has changed.
	std::unique_ptr<sh2rec::Rec> rec;
	bool rec_wanted = false;              // set before start() (the apps), or STV_REC=1; STV_INTERP=1 overrides both
	                                      // (it also makes the SCU DSP's native code, unless STV_SCUDSP_INTERP=1)
	void rec_frame();
	uint64_t rec_hash = 0;                // the program's bytes at the last VBLANK-in (made once they stay the same)
	bool rec_failed = false;
	bool rec_game = false;                // the native code was made from the game's program (else the BIOS's boot)

	// stand-ins: what touched them first
	struct first_use { std::string device; uint32_t addr; bool write; int cpu; uint32_t pc; };
	std::vector<first_use> firsts;
	std::map<std::string, bool> seen;
	void note(const char *dev, uint32_t a, bool w, int c);

private:
	void scanline(int c, int32_t param);      // timer_device scanline_tick, then saturn_scanline / saturn_slave_scanline
	int get_vblank_start_position() const;
	int get_ystep_count() const;
	int get_vblank_duration() const;
	int get_hblank_duration() const;
	int get_pixel_clock() const;
	void vdp2_dynamic_res_change();
	uint16_t vdp2_regs_r(uint32_t offset);
	void vdp2_regs_w(uint32_t offset, uint16_t data, uint16_t mem_mask);
	void dot_select_w(int state);
	void system_reset_w(int state);
	void system_halt_w(int state);
	void minit_w();
	void sinit_w();
	uint8_t ioga_r(uint32_t offset);
	void ioga_w(uint32_t offset, uint8_t data);
	uint16_t TVMD() const { return vdp2_regs[0]; }
	int minit_boost_us = 400, sinit_boost_us = 400;
	attotime minit_boost_timeslice, sinit_boost_timeslice;
};

} // namespace stv

// The SH-2 recompiler: the game's program in WRAM-H made into native code (ARM64 or x86-64, with SLJIT) for both of
// the ST-V's SH-2s, the way VF2 and VF3 Recomp make their main CPU's (docs/step5-recomp.md).
//
// The program is what the boot copied into WRAM-H from the player's cart; nothing of it is kept here. It is walked
// from the address map (src/sh2/stv_map.cpp: entry points from step 1's runs, addresses only), and every halfword the
// walk reaches gets native code and a label, so it can be entered wherever the flow or an interrupt's return lands.
//
// MAME's interpreter loop is kept exactly (sh2.h, cpu::body): every instruction takes its cycles off the count, the
// slice ends where the interpreter's would (between a delayed branch and its slot too), and anything that can take an
// interrupt or change the flow some other way (LDC SR, RTE, TRAPA, SLEEP, illegal opcodes) runs the interpreter's own
// handler. Common instructions are native; the rest call their handler with the decoding fixed. The CPU's state
// stays in the interpreter's struct, so the code can stop after any instruction. The native code runs only while
// every halfword it was made from is in RAM unchanged; anything else runs on the interpreter.
#pragma once
#include "sh2.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace sh2rec {

// The address maps this build ships with (src/sh2/stv_map.cpp)
extern const uint32_t map_vfremix[], map_vfkids[];
extern const size_t map_vfremix_count, map_vfkids_count;
// the BIOS's boot: its code in WRAM-H before the game's copy (with the resident dispatcher), and in its ROM
extern const uint32_t map_vfremix_boot[], map_vfkids_boot[], map_vfremix_rom[], map_vfkids_rom[];
extern const size_t map_vfremix_boot_count, map_vfkids_boot_count, map_vfremix_rom_count, map_vfkids_rom_count;
// Die Hard Arcade's, the same three (docs/diehard.md)
extern const uint32_t map_diehard[], map_diehard_boot[], map_diehard_rom[];
extern const size_t map_diehard_count, map_diehard_boot_count, map_diehard_rom_count;

struct Stats
{
	size_t instructions = 0, native = 0, code_bytes = 0;
	double ms = 0;
};

// Which halfwords to compile: the walk from the seeds (SH-2 addresses in WRAM-H) through the direct flow; offsets
// into WRAM-H, ascending
std::vector<uint32_t> analyse(const uint8_t *ram, const uint32_t *seeds, size_t count);
// The interpreter's decoding: false for an opcode it runs as ILLEGAL
bool valid(uint16_t op);

class Rec : public sh2::recompiler
{
public:
	static constexpr uint32_t BASE = 0x06000000, SIZE = 0x100000;   // WRAM-H, as the SH-2 sees it

	Rec();
	~Rec() override;
	Rec(const Rec &) = delete;
	Rec &operator=(const Rec &) = delete;

	// ram: WRAM-H (1 MB, big-endian bytes: the board's wram_h); the code is made from what it holds now. False if no
	// code could be made (the interpreter then runs everything).
	bool build(uint8_t *ram, const uint32_t *map, size_t count, Stats *stats = nullptr);
	void execute(sh2::cpu &c) override;
	// PC watches (sh2.h, watch_pc: vertex3d's, on both CPUs): the PCs given to the next build() leave the native code
	// for the dispatcher, which calls the watch hook and runs that instruction on the interpreter (a delayed branch
	// whose slot is watched too: the slot then runs on the interpreter after it). Watched PCs the code wasn't made
	// for (outside WRAM-H, or a build before they were watched) put the CPU on the interpreter's hooked loop instead
	std::vector<uint32_t> hook_pcs;    // (for the next build: sorted)
	std::vector<uint32_t> built_hooks; // (the last build's)
	bool takes_watches(const sh2::cpu &c) const override;
	mutable struct { const sh2::cpu *c = nullptr; uint64_t key = ~0ull; bool ok = false; } tw[2];   // (takes_watches' answers, per CPU, by its watch_gen and the build)
	uint64_t steps_hooked = 0;         // (STV_REC_STATS: the interpreter's steps at hooked PCs)

	// A write to WRAM-H at offset off (size bytes) by anything but the native code (the interpreter, the other CPU,
	// DMA, the host)
	void written(uint32_t off, int size)
	{
		if (codemap.empty()) return;
		const uint32_t h0 = (off & (SIZE - 1)) >> 1, h1 = ((off + uint32_t(size) - 1) & (SIZE - 1)) >> 1;
		if (codemap[h0] || codemap[h1] || (h1 > h0 + 1 && codemap[h0 + 1])) code_written(off, size);
	}
	void code_written(uint32_t off, int size);
	size_t recheck();   // every compiled halfword against RAM: how many differ (and the native code off while any do)
	bool built() const { return code != nullptr; }
	bool enabled() const { return code != nullptr && !off; }
	uintptr_t lookup(uint32_t pc) const { return pc - BASE < SIZE && !(pc & 1) ? label[(pc - BASE) >> 1] : 0; }

	// what ran: entries into the native code, and the instructions the interpreter ran instead: while the code was
	// off (none made, or it differs from RAM), in a slice that started inside a delay slot or with an interrupt check
	// pending, and where no code was made (outside WRAM-H, or a halfword the walk didn't reach)
	uint64_t entries = 0, steps_off = 0, steps_delay = 0, steps_unmapped = 0;
	std::vector<uint32_t> unmapped;   // the WRAM-H addresses of the last kind (the first 256)
	uint64_t builds = 0;
	bool report = false;               // STV_REC_STATS=1: what ran, printed when it goes
	bool stats_on = getenv("STV_REC_STATS") != nullptr;
	uint64_t steps_outside = 0;
	std::vector<uint32_t> unmapped_n;  // (with STV_REC_STATS: per halfword, the interpreter's steps there for want of code)

	size_t instructions = 0, mismatched = 0;
	uint8_t off = 1;                   // nonzero while the native code may not run

	// Wait loops, skipped exactly (VF2's and VF3's spin loops; docs/step5-recomp.md): a few instructions run again
	// and again until something outside the CPU changes what they read. Within a slice nothing but the running CPU
	// changes memory (the other CPU, the 68000, DMA and the devices' timers run between slices), so once a whole
	// round has run since the native code was entered, each later round in the slice does the same as the one
	// before: the same registers and T, the same values stored, and the counters it keeps in memory one step
	// further. The rounds that can't reach the slice's end are skipped, their cycles taken and their counters
	// stepped, and the last ones run as they would have.
	struct Spin
	{
		struct Load { int8_t base, index; int32_t disp; uint8_t size; };   // read in the round from register(s): base -1 GBR; index 0: + R0, -1 none
		struct Fixed { uint32_t a; uint8_t size; uint32_t v; };            // a PC-relative constant the round's analysis took (checked: it's data, not code)
		struct Count { uint32_t a; int32_t step; uint8_t size; };          // a counter in WRAM-H the round steps
		uint32_t head = 0, exit = 0, skip = 0;   // the first instruction; the BT or BF that leaves the loop when not taken; where the skip is made
		int cost = 0;                  // the cycles a round takes
		uint64_t calls = 0, skipped = 0;   // (STV_REC_STATS)
		uint64_t ran = 0;              // the entry (gen) in which the code last ran the loop's first instruction, or 0 once it left
		std::vector<Load> loads;
		std::vector<Fixed> fixed;
		std::vector<Count> counts;
		std::vector<std::pair<uint32_t, uint8_t>> stored;   // WRAM-H offsets and sizes the round stores to
	};
	std::vector<Spin> spins;
	uint64_t gen = 0;                  // native code entries (a round counts once the loop's first instruction ran in this one)
	uint64_t spin_skips = 0, spin_cycles = 0, spin_calls = 0;   // (STV_REC_STATS)
	std::vector<uint8_t> codemap;      // per halfword of WRAM-H: compiled (two guard entries at the end)
	std::vector<uint16_t> compiled;    // per halfword: the opcode it was made from
	std::vector<uint8_t> bad;          // per halfword: compiled, and RAM differs now
	std::vector<uint8_t> hooked;       // per halfword: an exit to the dispatcher (hook_pcs)
	std::vector<uintptr_t> label;      // per halfword: its native code, or 0
	std::vector<uint32_t> list;        // the compiled halfwords' offsets
	uint32_t chunk_lo = 0;             // (recheck's: the program's bytes from chunk_lo, 8 at a time, and which are compiled)
	std::vector<uint64_t> chunk_img, chunk_mask;
	uint8_t *ram = nullptr;

private:
	void *code = nullptr;
	void (*entry)(void *state, void *cpu, uintptr_t label) = nullptr;
	friend struct Gen;
};

// ---- checking: the interpreter against the native code, from the same state and memory ----

// A bus for checks: WRAM-H at the board's addresses (the board's own fast-path rule), everything else a made-up
// device whose reads are a hash of the address and how many device accesses came before, every device access logged
struct test_bus : sh2::bus
{
	struct access
	{
		uint32_t a, v;
		uint8_t size, write;
		bool operator==(const access &o) const { return a == o.a && v == o.v && size == o.size && write == o.write; }
	};
	uint8_t *ram = nullptr;
	Rec *rec = nullptr;           // told of WRAM-H writes (as the board tells it)
	std::vector<access> log;
	uint32_t n = 0;
	uint32_t low_write = ~0u;      // the lowest WRAM-H offset written through the bus
	static bool wram(uint32_t a) { return (a & 0xde000000) == 0x06000000; }
	uint32_t dev(uint32_t a, int size, bool write, uint32_t v);
	uint32_t rd(uint32_t a, int size);
	void wr(uint32_t a, uint32_t v, int size);
	uint8_t read8(uint32_t a) override { return uint8_t(rd(a, 1)); }
	uint16_t read16(uint32_t a) override { return uint16_t(rd(a, 2)); }
	uint32_t read32(uint32_t a) override { return rd(a, 4); }
	void write8(uint32_t a, uint8_t d) override { wr(a, d, 1); }
	void write16(uint32_t a, uint16_t d) override { wr(a, d, 2); }
	void write32(uint32_t a, uint32_t d) override { wr(a, d, 4); }
	int irq_vector(int line) override { return int(dev(0xfffffff0u + uint32_t(line), 1, false, 0) & 0x7f); }
};

// Whole CPU state for comparing (ea, the handlers' scratch, is left out: nothing reads it before writing it)
struct cpu_state
{
	uint32_t r[16], pc, pr, sr, gbr, vbr, mach, macl, delay, pending_irq, pending_nmi, test_irq;
	int32_t icount, internal_irq_level;
	uint8_t sleep_mode;
	static cpu_state of(const sh2::cpu &c);
	void put(sh2::cpu &c) const;
	bool operator==(const cpu_state &o) const;
	std::string diff(const cpu_state &o) const;   // the fields that differ, "name a/b"
};

// Made-up vectors: snippets of random opcodes (every opcode first, or every opcode in each delayed branch's slot),
// random states, slices of random length, the interpreter against native code made for them. No game data.
struct vector_counts
{
	uint64_t pass = 0, fail = 0, native = 0, code_hit = 0;
	std::vector<std::string> first_fails;
};
enum class vec_kind { opcodes, delay_slots };
// opcodes first_op, first_op + stride, ... (ops of them); per_op vectors each
// thorough: all of WRAM-H compared after every vector (else the data window, the snippets and what the interpreter wrote)
vector_counts run_vectors(vec_kind kind, uint32_t first_op, uint32_t ops, uint32_t stride, int per_op, uint64_t seed, bool log_fails, bool thorough = true);

// The start-up self-check (the VF apps' way: made-up input, no game data, both ways): false and why if the native
// code differs from the interpreter anywhere
bool self_check(std::string &why);

} // namespace sh2rec

// The SCU DSP: MAME 0.289's scudsp_cpu_device (third_party/mame/scudsp, unchanged) on the stand-in framework in
// scudsp_shim/, behind this interface so the SCU and board don't see that framework. The device itself is an
// execute device on our scheduler (exec()).
//
// Its program can also run as native code (scudsp_rec.inc, docs/step5-recomp.md): made with SLJIT when the program
// changes, kept by its contents, the interpreter's loop kept exactly. Off unless set_native(true) (the board does it
// when the SH-2 recompiler is wanted, unless STV_SCUDSP_INTERP=1).
#pragma once
#include "../emu/sched.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace stv {

// The DSP's whole state, for checks (MAME's members, in its order; the program and data RAMs; the cycle count)
struct scudsp_state
{
	uint8_t pc, ra, ct[4], delay, top, update_mul;
	uint16_t lop;
	uint32_t flags, rx, ry, pl, acl, ra0, wa0;
	uint16_t ph, ach;
	int64_t mul, alu;
	struct { uint32_t src, dst; uint16_t add, size, update, ex, dir, count; } dma;
	int32_t icount;
	uint32_t program[256], data[256];
	bool operator==(const scudsp_state &o) const;
	std::string diff(const scudsp_state &o) const;   // the fields that differ, "name a/b"
};

struct scudsp_port
{
	virtual ~scudsp_port() = default;
	virtual emu::exec_device &exec() = 0;
	virtual void start_device() = 0;   // device_t::start (not named device_start: that would override MAME's own)
	// the SCU's ports 0-3 (0x25FE0080-0x8C)
	virtual uint32_t program_control_r() = 0;
	virtual void program_control_w(uint32_t data, uint32_t mem_mask) = 0;
	virtual void program_w(uint32_t data) = 0;
	virtual void ram_address_control_w(uint32_t data) = 0;
	virtual uint32_t ram_address_r() = 0;
	virtual void ram_address_w(uint32_t data) = 0;
	// the SCU's side: end interrupt, DMA reads and writes (out_irq / in_dma / out_dma callbacks)
	std::function<void(int)> out_irq;
	std::function<uint16_t(uint32_t, uint16_t)> in_dma;
	std::function<void(uint32_t, uint16_t, uint16_t)> out_dma;
	// counts, for reports
	uint64_t program_starts = 0;
	virtual uint64_t instructions() const = 0;

	// native code: on or off (false if it can't be made here); STV_REC_STATS=1 prints what ran when it goes
	virtual bool set_native(bool on) = 0;
	virtual bool native() const = 0;
	bool report = false;
	// for checks: the whole state, and a call before each run of the device (a slice)
	virtual void get_state(scudsp_state &s) const = 0;
	virtual void put_state(const scudsp_state &s) = 0;
	std::function<void()> on_run;
};

std::unique_ptr<scudsp_port> make_scudsp();

// ---- checking the native code against the interpreter (scudsp_rec.inc) ----

struct scudsp_counts
{
	uint64_t pass = 0, fail = 0, vectors_native = 0, programs = 0, cycles = 0;
	std::vector<std::string> first_fails;
};
// Made-up vectors (no game data): opcodes of a kind, each in made-up programs with random neighbours, run from
// random states in slices of random length both ways, from its own address, after a branch (its delay slot) and
// entered in the slot. kind: 0 ALU and bus moves (the opcode's bits 8-29 enumerated: 4,194,304), 1 MVI (bits
// 19-29), 2 DMA (bits 8-17), 3 JMP (bits 19-25), 4 LPS/BTM, 5 END/ENDI, 6 the illegal group. stride: every n-th
// of them. per: vectors each.
scudsp_counts scudsp_check_kind(int kind, uint32_t stride, int per, uint64_t seed);
// A state taken from a real run: run both ways from it in slices (its own count first, then random ones) for
// about `cycles` cycles
void scudsp_check_state(const scudsp_state &s, int cycles, uint64_t seed, scudsp_counts &c);
// The start-up self-check (made-up vectors of every kind, both ways): false and why if they differ anywhere
bool scudsp_self_check(std::string &why);

} // namespace stv

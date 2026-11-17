// The SCU DSP's program as native code (ARM64 or x86-64, with SLJIT), included by scudsp_port.cpp (which names
// MAME's private members for it). docs/step5-recomp.md.
//
// The program is 256 words; the code is made when the host has written it and the DSP next runs, and kept by its
// contents (a game uploads the same few programs again and again). Every word gets native code and a label, as an
// instruction fetched at its own address; MAME's loop is kept exactly: each instruction takes its cycle off the count
// (DMA and END their own, in MAME's handlers), the slice ends after the instruction where the interpreter's would,
// and a jump's, loop's or MVI-to-PC's next word runs as its delay slot, then the target. The state stays in MAME's
// members, so the code can stop after any instruction. ALU, X/P/Y/A bus moves, the D1 move, MVI, JMP, LPS and BTM
// are native; DMA and END call MAME's own handlers; anything else (the illegal group, a jump in a delay slot, a
// slice that starts in a slot the code has no entry for) hands the rest of the slice to MAME's loop.
//
// Saved registers: S0 the device (scudsp_cpu_device), S1 the data RAM (256 words), S2 the label table, S3 the cycle
// count (MAME's m_icount, written back when leaving or calling a handler), S4 instructions run (added to the count
// for reports when leaving).
#ifndef SLJIT_CONFIG_AUTO
#define SLJIT_CONFIG_AUTO 1
#endif
// (SLJIT is third_party/sljit here, and in the VF apps, where this file is src/stv/machine, one folder further up)
#if __has_include("../../third_party/sljit/sljitLir.h")
#include "../../third_party/sljit/sljitLir.h"
#else
#include "../../../third_party/sljit/sljitLir.h"
#endif
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

namespace stv {
namespace {

// where MAME's members are in the device
struct dsp_offsets
{
	sljit_sw pc, flags, ct[4], delay, top, lop, rx, mul, ry, alu, ph, pl, ach, acl, ra0, wa0, icount, instr;
	explicit dsp_offsets(scudsp_cpu_device &d)
	{
		auto at = [&](const auto &m) { return sljit_sw(reinterpret_cast<const char *>(&m) - reinterpret_cast<const char *>(&d)); };
		pc = at(DSPM(d, m_pc)); flags = at(DSPM(d, m_flags));
		ct[0] = at(DSPM(d, m_ct0)); ct[1] = at(DSPM(d, m_ct1)); ct[2] = at(DSPM(d, m_ct2)); ct[3] = at(DSPM(d, m_ct3));
		delay = at(DSPM(d, m_delay)); top = at(DSPM(d, m_top)); lop = at(DSPM(d, m_lop));
		rx = at(DSPM(d, m_rx)); mul = at(DSPM(d, m_mul)); ry = at(DSPM(d, m_ry)); alu = at(DSPM(d, m_alu));
		ph = at(DSPM(d, m_ph)); pl = at(DSPM(d, m_pl)); ach = at(DSPM(d, m_ach)); acl = at(DSPM(d, m_acl));
		ra0 = at(DSPM(d, m_ra0)); wa0 = at(DSPM(d, m_wa0)); icount = at(DSPM(d, m_icount)); instr = at(d.instructions_run);
	}
};

// MAME's DMA and END, as the interpreter calls them
void dsp_h_dma(scudsp_cpu_device *d, uint32_t op) { (d->*robbed(t_op_dma{}))(op); }
void dsp_h_end(scudsp_cpu_device *d, uint32_t op) { (d->*robbed(t_op_end{}))(op); }

constexpr uint32_t F_V = 1u << 19, F_C = 1u << 20, F_Z = 1u << 21, F_S = 1u << 22, F_T0 = 1u << 23;

struct dsp_gen
{
	sljit_compiler *C = nullptr;
	const uint32_t *op;
	dsp_offsets o;
	sljit_label *N[256] = {}, *D[256] = {};
	std::vector<std::pair<sljit_jump *, int>> to_n;
	std::vector<sljit_jump *> to_dispatch;
	// leaving: pc | delay << 8 | DYN (PC is already in m_pc) | BAIL (MAME's loop goes on with the rest of the slice)
	enum : uint32_t { DYN = 1u << 16, BAIL = 1u << 17 };
	std::map<uint32_t, std::vector<sljit_jump *>> exits;
	size_t native = 0, handed = 0;

	// where the instruction runs: fetched at its own address (PC its address + 1), or as a delay slot (PC the
	// target, already in m_pc; t when known here)
	struct Ctx { bool slot = false, dyn = false; uint8_t t = 0; };

	dsp_gen(const uint32_t *program, scudsp_cpu_device &d) : op(program), o(d) {}

	// ---- state ----
	void ld(sljit_s32 kind, sljit_s32 R, sljit_sw off) { sljit_emit_op1(C, kind, R, 0, SLJIT_MEM1(SLJIT_S0), off); }
	void st(sljit_s32 kind, sljit_sw off, sljit_s32 R) { sljit_emit_op1(C, kind, SLJIT_MEM1(SLJIT_S0), off, R, 0); }
	void sti(sljit_s32 kind, sljit_sw off, sljit_sw v) { sljit_emit_op1(C, kind, SLJIT_MEM1(SLJIT_S0), off, SLJIT_IMM, v); }
	void op2(sljit_s32 k, sljit_s32 D_, sljit_s32 A, sljit_s32 B) { sljit_emit_op2(C, k, D_, 0, A, 0, B, 0); }
	void op2i(sljit_s32 k, sljit_s32 D_, sljit_s32 A, sljit_sw v) { sljit_emit_op2(C, k, D_, 0, A, 0, SLJIT_IMM, v); }
	void imm(sljit_s32 R, sljit_sw v) { sljit_emit_op1(C, SLJIT_MOV, R, 0, SLJIT_IMM, v); }

	// the data RAM word for M0-M3 (scudsp_readmem(m_ctN, N): the space wraps at 256 words) into Rx
	void mem_index(sljit_s32 Rx, int m)
	{
		ld(SLJIT_MOV_U8, Rx, o.ct[m]);
		if (m) op2i(SLJIT_OR, Rx, Rx, m << 6);
		op2i(SLJIT_AND, Rx, Rx, 0xff);
	}
	void read_mem(sljit_s32 R, int m, sljit_s32 Rx)
	{
		mem_index(Rx, m);
		sljit_emit_op1(C, SLJIT_MOV_U32, R, 0, SLJIT_MEM2(SLJIT_S1, Rx), 2);
	}
	void write_mem(int m, sljit_s32 R, sljit_s32 Rx)
	{
		mem_index(Rx, m);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM2(SLJIT_S1, Rx), 2, R, 0);
	}
	void inc_ct(int m, sljit_s32 Rx)
	{
		ld(SLJIT_MOV_U8, Rx, o.ct[m]);
		op2i(SLJIT_ADD, Rx, Rx, 1);
		op2i(SLJIT_AND, Rx, Rx, 0x3f);
		st(SLJIT_MOV_U8, o.ct[m], Rx);
	}
	// flags: bit = (R != 0) at `shift` (R 0/1 already), or from the last op's condition
	void flag_cond(sljit_s32 Rf, sljit_s32 type, int shift)
	{
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R3, 0, type);
		op2i(SLJIT_SHL32, SLJIT_R3, SLJIT_R3, shift);
		op2(SLJIT_OR32, Rf, Rf, SLJIT_R3);
	}
	void flag_bit(sljit_s32 Rf, sljit_s32 Rsrc, int bit, int shift)   // (Rsrc >> bit) & 1, 32-bit
	{
		op2i(SLJIT_LSHR32, SLJIT_R3, Rsrc, bit);
		if (bit != 31) op2i(SLJIT_AND32, SLJIT_R3, SLJIT_R3, 1);
		op2i(SLJIT_SHL32, SLJIT_R3, SLJIT_R3, shift);
		op2(SLJIT_OR32, Rf, Rf, SLJIT_R3);
	}

	// get_source_mem_reg_value: into R0 (R1 scratch)
	void src(int mode)
	{
		if (mode < 4) read_mem(SLJIT_R0, mode, SLJIT_R1);
		else if (mode < 8) { read_mem(SLJIT_R0, mode - 4, SLJIT_R1); inc_ct(mode - 4, SLJIT_R1); }
		else if (mode == 9) { ld(SLJIT_MOV, SLJIT_R0, o.alu); sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_R0, 0); }
		else if (mode == 10) { ld(SLJIT_MOV, SLJIT_R0, o.alu); op2i(SLJIT_LSHR, SLJIT_R0, SLJIT_R0, 16); sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_R0, 0); }
		else imm(SLJIT_R0, 0);
	}
	// set_dest_mem_reg: from R0 (R1 scratch)
	void dest(int mode)
	{
		switch (mode) {
		case 0: case 1: case 2: case 3: write_mem(mode, SLJIT_R0, SLJIT_R1); inc_ct(mode, SLJIT_R1); break;
		case 4: st(SLJIT_MOV32, o.rx, SLJIT_R0); break;
		case 5:
			st(SLJIT_MOV32, o.pl, SLJIT_R0);
			op2i(SLJIT_ASHR32, SLJIT_R1, SLJIT_R0, 31);
			st(SLJIT_MOV_U16, o.ph, SLJIT_R1);
			break;
		case 6: st(SLJIT_MOV32, o.ra0, SLJIT_R0); break;
		case 7: st(SLJIT_MOV32, o.wa0, SLJIT_R0); break;
		case 10: st(SLJIT_MOV_U16, o.lop, SLJIT_R0); break;
		case 11: st(SLJIT_MOV_U8, o.top, SLJIT_R0); break;
		case 12: case 13: case 14: case 15:
			op2i(SLJIT_AND, SLJIT_R1, SLJIT_R0, 0x3f);
			st(SLJIT_MOV_U8, o.ct[mode - 12], SLJIT_R1);
			break;
		default: break;   // 8, 9: nothing
		}
	}

	// op_alu
	void alu(uint32_t x)
	{
		const int k = (x >> 26) & 15;
		if (k == 6) {   // AD2: (PH:PL) + (ACH:ACL), 64-bit as MAME keeps it
			ld(SLJIT_MOV_S16, SLJIT_R0, o.ph);
			op2i(SLJIT_SHL, SLJIT_R0, SLJIT_R0, 32);
			ld(SLJIT_MOV_U32, SLJIT_R1, o.pl);
			op2(SLJIT_OR, SLJIT_R0, SLJIT_R0, SLJIT_R1);
			ld(SLJIT_MOV_S16, SLJIT_R1, o.ach);
			op2i(SLJIT_SHL, SLJIT_R1, SLJIT_R1, 32);
			ld(SLJIT_MOV_U32, SLJIT_R2, o.acl);
			op2(SLJIT_OR, SLJIT_R1, SLJIT_R1, SLJIT_R2);
			op2(SLJIT_ADD, SLJIT_R2, SLJIT_R0, SLJIT_R1);
			st(SLJIT_MOV, o.alu, SLJIT_R2);
			ld(SLJIT_MOV_U32, SLJIT_R5, o.flags);
			op2i(SLJIT_AND32, SLJIT_R5, SLJIT_R5, sljit_sw(int32_t(~(F_Z | F_S | F_C | F_V))));
			op2i(SLJIT_SHL, SLJIT_R3, SLJIT_R2, 16);   // Z: bits 0-47
			sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_Z, SLJIT_R3, 0, SLJIT_IMM, 0);
			flag_cond(SLJIT_R5, SLJIT_ZERO, 21);
			op2i(SLJIT_LSHR, SLJIT_R4, SLJIT_R2, 32);   // bits 32-63 of the sum: S bit 47, C bit 48
			flag_bit(SLJIT_R5, SLJIT_R4, 15, 22);
			flag_bit(SLJIT_R5, SLJIT_R4, 16, 20);
			op2(SLJIT_XOR, SLJIT_R3, SLJIT_R2, SLJIT_R0);
			op2(SLJIT_XOR, SLJIT_R4, SLJIT_R2, SLJIT_R1);
			op2(SLJIT_AND, SLJIT_R4, SLJIT_R3, SLJIT_R4);
			op2i(SLJIT_LSHR, SLJIT_R4, SLJIT_R4, 32);
			flag_bit(SLJIT_R5, SLJIT_R4, 15, 19);
			st(SLJIT_MOV32, o.flags, SLJIT_R5);
		} else if (k == 1 || k == 2 || k == 3 || k == 4 || k == 5 || (k >= 8 && k <= 11) || k == 15) {
			ld(SLJIT_MOV_U32, SLJIT_R0, o.acl);
			ld(SLJIT_MOV_U32, SLJIT_R1, o.pl);
			switch (k) {
			case 1: op2(SLJIT_AND32, SLJIT_R2, SLJIT_R0, SLJIT_R1); break;
			case 2: op2(SLJIT_OR32, SLJIT_R2, SLJIT_R0, SLJIT_R1); break;
			case 3: op2(SLJIT_XOR32, SLJIT_R2, SLJIT_R0, SLJIT_R1); break;
			case 4: op2(SLJIT_ADD32, SLJIT_R2, SLJIT_R0, SLJIT_R1); break;
			case 5: op2(SLJIT_SUB32, SLJIT_R2, SLJIT_R0, SLJIT_R1); break;
			case 8: op2i(SLJIT_ASHR32, SLJIT_R2, SLJIT_R0, 1); break;
			case 9: op2i(SLJIT_ROTR32, SLJIT_R2, SLJIT_R0, 1); break;
			case 10: op2i(SLJIT_SHL32, SLJIT_R2, SLJIT_R0, 1); break;
			case 11: op2i(SLJIT_ROTL32, SLJIT_R2, SLJIT_R0, 1); break;
			case 15: op2i(SLJIT_ROTL32, SLJIT_R2, SLJIT_R0, 8); break;
			}
			sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R2, 0, SLJIT_R2, 0);
			// ALU = the 32-bit result | ALU's bits 32-47 (bits 48-63 cleared)
			ld(SLJIT_MOV, SLJIT_R3, o.alu);
			op2i(SLJIT_AND, SLJIT_R3, SLJIT_R3, sljit_sw(0x0000ffff00000000ll));
			op2(SLJIT_OR, SLJIT_R3, SLJIT_R3, SLJIT_R2);
			st(SLJIT_MOV, o.alu, SLJIT_R3);
			const uint32_t mask = (k == 4 || k == 5) ? (F_Z | F_S | F_C | F_V) : (F_Z | F_S | F_C);
			ld(SLJIT_MOV_U32, SLJIT_R5, o.flags);
			op2i(SLJIT_AND32, SLJIT_R5, SLJIT_R5, sljit_sw(int32_t(~mask)));
			// Z (OR: the result taken as 0 when negative, so Z when <= 0)
			if (k == 2) {
				sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_SIG_LESS_EQUAL, SLJIT_R2, 0, SLJIT_IMM, 0);
				flag_cond(SLJIT_R5, SLJIT_SIG_LESS_EQUAL, 21);
			} else {
				sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R2, 0, SLJIT_IMM, 0);
				flag_cond(SLJIT_R5, SLJIT_ZERO, 21);
			}
			flag_bit(SLJIT_R5, SLJIT_R2, 31, 22);   // S
			switch (k) {                             // C
			case 4: case 5: flag_bit(SLJIT_R5, SLJIT_R2, 31, 20); break;   // (bit 32 of the sign-extended result)
			case 8: case 10: case 11: flag_bit(SLJIT_R5, SLJIT_R0, 31, 20); break;
			case 9: flag_bit(SLJIT_R5, SLJIT_R0, 0, 20); break;
			case 15: flag_bit(SLJIT_R5, SLJIT_R0, 24, 20); break;
			default: break;
			}
			if (k == 4) {   // V: (r ^ acl) & (r ^ pl)
				op2(SLJIT_XOR32, SLJIT_R3, SLJIT_R2, SLJIT_R0);
				op2(SLJIT_XOR32, SLJIT_R4, SLJIT_R2, SLJIT_R1);
				op2(SLJIT_AND32, SLJIT_R4, SLJIT_R3, SLJIT_R4);
				flag_bit(SLJIT_R5, SLJIT_R4, 31, 19);
			} else if (k == 5) {   // V: (pl ^ acl) & (pl ^ r)
				op2(SLJIT_XOR32, SLJIT_R3, SLJIT_R1, SLJIT_R0);
				op2(SLJIT_XOR32, SLJIT_R4, SLJIT_R1, SLJIT_R2);
				op2(SLJIT_AND32, SLJIT_R4, SLJIT_R3, SLJIT_R4);
				flag_bit(SLJIT_R5, SLJIT_R4, 31, 19);
			}
			st(SLJIT_MOV32, o.flags, SLJIT_R5);
		}
		// (0, 7, 12-14: no ALU operation)

		bool upd_ct[4] = {}, upd_mul = false;
		auto bus_mem = [&](int m) { if (m & 4) { m &= 3; upd_ct[m] = true; } return m; };
		if (x & 0x2000000) {   // MOV [s],X
			read_mem(SLJIT_R0, bus_mem((x >> 20) & 7), SLJIT_R1);
			st(SLJIT_MOV32, o.rx, SLJIT_R0);
			upd_mul = true;
		}
		switch ((x >> 23) & 3) {
		case 2:   // MOV MUL,P
			ld(SLJIT_MOV, SLJIT_R0, o.mul);
			st(SLJIT_MOV32, o.pl, SLJIT_R0);
			op2i(SLJIT_LSHR, SLJIT_R0, SLJIT_R0, 32);
			st(SLJIT_MOV_U16, o.ph, SLJIT_R0);
			break;
		case 3:   // MOV [s],P
			read_mem(SLJIT_R0, bus_mem((x >> 20) & 7), SLJIT_R1);
			st(SLJIT_MOV32, o.pl, SLJIT_R0);
			op2i(SLJIT_ASHR32, SLJIT_R0, SLJIT_R0, 31);
			st(SLJIT_MOV_U16, o.ph, SLJIT_R0);
			break;
		default: break;
		}
		if (x & 0x80000) {   // MOV [s],Y
			read_mem(SLJIT_R0, bus_mem((x >> 14) & 7), SLJIT_R1);
			st(SLJIT_MOV32, o.ry, SLJIT_R0);
			upd_mul = true;
		}
		switch ((x >> 17) & 3) {
		case 1:   // CLR A
			sti(SLJIT_MOV32, o.acl, 0);
			sti(SLJIT_MOV_U16, o.ach, 0);
			break;
		case 2:   // MOV ALU,A
			ld(SLJIT_MOV, SLJIT_R0, o.alu);
			st(SLJIT_MOV32, o.acl, SLJIT_R0);
			op2i(SLJIT_LSHR, SLJIT_R0, SLJIT_R0, 32);
			st(SLJIT_MOV_U16, o.ach, SLJIT_R0);
			break;
		case 3:   // MOV [s],A
			read_mem(SLJIT_R0, bus_mem((x >> 14) & 7), SLJIT_R1);
			st(SLJIT_MOV32, o.acl, SLJIT_R0);
			op2i(SLJIT_ASHR32, SLJIT_R0, SLJIT_R0, 31);
			st(SLJIT_MOV_U16, o.ach, SLJIT_R0);
			break;
		default: break;
		}
		for (int m = 0; m < 4; m++)
			if (upd_ct[m]) inc_ct(m, SLJIT_R1);
		switch ((x >> 12) & 3) {   // D1
		case 1: imm(SLJIT_R0, sljit_sw(int32_t(int8_t(x & 0xff)))); dest((x >> 8) & 15); break;
		case 3: src(x & 15); dest((x >> 8) & 15); break;
		default: break;
		}
		if (upd_mul) {
			ld(SLJIT_MOV_S32, SLJIT_R0, o.rx);
			ld(SLJIT_MOV_S32, SLJIT_R1, o.ry);
			op2(SLJIT_MUL, SLJIT_R0, SLJIT_R0, SLJIT_R1);
			st(SLJIT_MOV, o.mul, SLJIT_R0);
		}
	}

	// ---- flow ----
	void leave(sljit_jump *j, uint32_t key) { exits[key].push_back(j); }
	void count()
	{
		op2i(SLJIT_SUB32, SLJIT_S3, SLJIT_S3, 1);
		op2i(SLJIT_ADD, SLJIT_S4, SLJIT_S4, 1);
	}
	void check(uint32_t key) { leave(sljit_emit_cmp(C, SLJIT_SIG_LESS_EQUAL | SLJIT_32, SLJIT_S3, 0, SLJIT_IMM, 0), key); }
	void go(int t) { to_n.push_back({ sljit_emit_jump(C, SLJIT_JUMP), t }); }
	void dispatch() { to_dispatch.push_back(sljit_emit_jump(C, SLJIT_JUMP)); }
	// after an instruction that leaves the flow as it was: the slice's end, else the next word (straight on from a
	// word fetched at its address: the main loop emits them in order) or the slot's target
	void next(int a, const Ctx &x)
	{
		if (!x.slot) {
			const int a1 = (a + 1) & 0xff;
			check(uint32_t(a1));
			if (a1 == 0) go(0);
			return;
		}
		check(DYN);
		if (x.dyn) dispatch();
		else go(x.t);
	}
	// MAME's loop goes on from this instruction
	void bail(int a, const Ctx &x)
	{
		handed++;
		leave(sljit_emit_jump(C, SLJIT_JUMP), x.slot ? (BAIL | DYN | uint32_t(a) << 8) : (BAIL | uint32_t(a)));
	}
	// a handler of MAME's (it takes its own cycles)
	void handler(int a, const Ctx &x, void (*fn)(scudsp_cpu_device *, uint32_t), uint32_t opc)
	{
		if (!x.slot) sti(SLJIT_MOV_U8, o.pc, (a + 1) & 0xff);
		sti(SLJIT_MOV_U8, o.delay, 0);
		st(SLJIT_MOV32, o.icount, SLJIT_S3);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S0, 0);
		imm(SLJIT_R1, sljit_sw(opc));
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2V(P, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(fn));
		ld(SLJIT_MOV_S32, SLJIT_S3, o.icount);
		op2i(SLJIT_ADD, SLJIT_S4, SLJIT_S4, 1);
		next(a, x);
	}
	// compute_condition: the jump that skips the taken path, or none (always taken); never: *never set
	sljit_jump *cond(uint32_t c, bool *never)
	{
		uint32_t mask = 0;
		switch (c & 15) {
		case 1: mask = F_Z; break;
		case 2: mask = F_S; break;
		case 3: mask = F_Z | F_S; break;
		case 4: mask = F_C; break;
		case 8: mask = F_T0; break;
		default: break;
		}
		*never = false;
		if (!mask) { *never = (c & 0x20) != 0; return nullptr; }
		ld(SLJIT_MOV_U32, SLJIT_R0, o.flags);
		op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, sljit_sw(mask));
		return sljit_emit_cmp(C, ((c & 0x20) ? SLJIT_EQUAL : SLJIT_NOT_EQUAL) | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
	}
	// taken, at a word fetched at its address: m_delay = a + 1, m_pc = t (static) or TOP; the slot, then the target
	void taken(int a, int t)
	{
		const int a1 = (a + 1) & 0xff;
		count();
		if (t < 0) {
			ld(SLJIT_MOV_U8, SLJIT_R0, o.top);
			st(SLJIT_MOV_U8, o.pc, SLJIT_R0);
		}
		if (a1 == 0) {   // (m_delay 0: no slot)
			if (t < 0) { check(DYN); dispatch(); }
			else { check(uint32_t(t)); go(t); }
			return;
		}
		if (t < 0) check(DYN | uint32_t(a1) << 8);
		else {
			check(uint32_t(t) | uint32_t(a1) << 8);
			sti(SLJIT_MOV_U8, o.pc, t);
		}
		insn(a1, Ctx{ true, t < 0, uint8_t(t < 0 ? 0 : t) });
	}
	void not_taken(sljit_jump *nt, int a, const Ctx &x)
	{
		if (!nt) return;
		sljit_set_label(nt, sljit_emit_label(C));
		count();
		next(a, x);
	}

	void insn(int a, const Ctx &x)
	{
		const uint32_t w = op[a];
		const int a1 = (a + 1) & 0xff;
		switch (w >> 30) {
		case 0: native++; alu(w); count(); next(a, x); return;
		case 1: bail(a, x); return;   // (illegal: MAME's fatal error)
		case 2: {   // MVI
			const int d = (w >> 26) & 15;
			const bool cnd = (w & 0x2000000) != 0;
			const int32_t v = cnd ? (int32_t(w << 13) >> 13) : (int32_t(w << 7) >> 7);
			if (d == 12 && x.slot) { bail(a, x); return; }
			native++;
			bool never = false;
			sljit_jump *nt = cnd ? cond((w & 0x3f80000) >> 19, &never) : nullptr;
			if (never || d == 11 || d > 12) { if (nt) sljit_set_label(nt, sljit_emit_label(C)); count(); next(a, x); return; }
			if (d < 11) {
				imm(SLJIT_R0, v);
				dest(d);
				if (nt) sljit_set_label(nt, sljit_emit_label(C));
				count();
				next(a, x);
				return;
			}
			sti(SLJIT_MOV_U8, o.top, a1);   // MVI to PC: m_delay = m_top = m_pc, m_pc = the value
			taken(a, v & 0xff);
			not_taken(nt, a, x);
			return;
		}
		default:
			switch ((w >> 28) & 3) {
			case 0: native++; handler(a, x, dsp_h_dma, w); return;
			case 3: native++; handler(a, x, dsp_h_end, w); return;
			case 1: {   // JMP
				if (x.slot) { bail(a, x); return; }
				native++;
				bool never = false;
				sljit_jump *nt = (w & 0x3f80000) ? cond((w & 0x3f80000) >> 19, &never) : nullptr;
				if (never) { count(); next(a, x); return; }
				taken(a, w & 0xff);
				not_taken(nt, a, x);
				return;
			}
			default: {   // LPS (the word after it again) / BTM (back to TOP), while LOP isn't 0
				if (x.slot) { bail(a, x); return; }
				native++;
				ld(SLJIT_MOV_U16, SLJIT_R0, o.lop);
				sljit_jump *nt = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
				op2i(SLJIT_SUB, SLJIT_R0, SLJIT_R0, 1);
				st(SLJIT_MOV_U16, o.lop, SLJIT_R0);
				taken(a, (w & 0x8000000) ? a : -1);
				not_taken(nt, a, x);
				return;
			}
			}
		}
	}

	// entry(device, data RAM, table): 0 at the slice's end, 1 when MAME's loop is to go on
	void *build(uintptr_t *table, size_t *bytes)
	{
		C = sljit_create_compiler(nullptr);
		if (!C) return nullptr;
		sljit_emit_enter(C, 0, SLJIT_ARGS3(W, P, P, P), 6, 5, 0);
		ld(SLJIT_MOV_S32, SLJIT_S3, o.icount);
		imm(SLJIT_S4, 0);
		ld(SLJIT_MOV_U8, SLJIT_R0, o.delay);
		sljit_jump *no_delay = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
		op2i(SLJIT_ADD, SLJIT_R0, SLJIT_R0, 256);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM2(SLJIT_S2, SLJIT_R0), 3);
		sljit_jump *no_entry = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0);
		sljit_emit_ijump(C, SLJIT_JUMP, SLJIT_R1, 0);
		sljit_label *dsp = sljit_emit_label(C);
		sljit_set_label(no_delay, dsp);
		ld(SLJIT_MOV_U8, SLJIT_R0, o.pc);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM2(SLJIT_S2, SLJIT_R0), 3);
		sljit_emit_ijump(C, SLJIT_JUMP, SLJIT_R1, 0);
		sljit_set_label(no_entry, sljit_emit_label(C));
		sljit_emit_return(C, SLJIT_MOV, SLJIT_IMM, 1);   // (nothing run: MAME's loop runs the slice)

		for (int a = 0; a < 256; a++) {
			N[a] = sljit_emit_label(C);
			insn(a, Ctx{});
		}
		// entries in a delay slot (a slice that ended between a jump and its slot): the words after this program's
		// jumps, loops and MVIs to PC
		for (int a = 0; a < 255; a++) {
			const uint32_t w = op[a];
			const bool flow = (w >> 28) == 0xd || (w >> 28) == 0xe || ((w >> 30) == 2 && ((w >> 26) & 15) == 12);
			if (!flow) continue;
			D[a + 1] = sljit_emit_label(C);
			insn(a + 1, Ctx{ true, true, 0 });
		}
		sljit_label *ret[2];
		for (int r = 0; r < 2; r++) {
			ret[r] = sljit_emit_label(C);
			st(SLJIT_MOV32, o.icount, SLJIT_S3);
			ld(SLJIT_MOV, SLJIT_R0, o.instr);
			op2(SLJIT_ADD, SLJIT_R0, SLJIT_R0, SLJIT_S4);
			st(SLJIT_MOV, o.instr, SLJIT_R0);
			sljit_emit_return(C, SLJIT_MOV, SLJIT_IMM, r);
		}
		for (auto &[key, js] : exits) {
			sljit_label *l = sljit_emit_label(C);
			for (sljit_jump *j : js) sljit_set_label(j, l);
			if (!(key & DYN)) sti(SLJIT_MOV_U8, o.pc, key & 0xff);
			sti(SLJIT_MOV_U8, o.delay, (key >> 8) & 0xff);
			sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), ret[(key & BAIL) ? 1 : 0]);
		}
		for (sljit_jump *j : to_dispatch) sljit_set_label(j, dsp);
		for (auto &[j, t] : to_n) sljit_set_label(j, N[t]);
		void *code = sljit_generate_code(C, 0, nullptr);
		if (code) {
			*bytes = sljit_get_generated_code_size(C);
			for (int a = 0; a < 256; a++) {
				table[a] = sljit_get_label_addr(N[a]);
				table[256 + a] = D[a] ? sljit_get_label_addr(D[a]) : 0;
			}
		}
		sljit_free_compiler(C);
		return code;
	}
};

} // namespace

// The programs made, by their contents; the one in the DSP now
struct scudsp_rec
{
	struct program
	{
		uint32_t op[256];
		uint64_t hash = 0, used = 0;
		void *code = nullptr;
		sljit_sw (*entry)(void *, void *, void *) = nullptr;
		uintptr_t table[512] = {};
		size_t bytes = 0;
	};
	static constexpr size_t KEEP = 8;
	std::vector<std::unique_ptr<program>> programs;
	program *cur = nullptr;
	bool changed = true;
	uint64_t made = 0, found = 0, runs = 0, handed = 0, tick = 0;
	size_t native_words = 0, handed_words = 0;
	double ms = 0;

	~scudsp_rec()
	{
		for (auto &p : programs) if (p->code) sljit_free_code(p->code, nullptr);
	}
	void print() const
	{
		fprintf(stderr, "SCU DSP native code: %llu programs made (%.1f ms), %llu found again; %llu runs, %llu handed to the interpreter part-way\n",
				(unsigned long long)made, ms, (unsigned long long)found, (unsigned long long)runs, (unsigned long long)handed);
	}
	program *find(scudsp_cpu_device &d, const uint32_t *prog)
	{
		uint64_t h = 1469598103934665603ull;
		for (int i = 0; i < 256; i++) h = (h ^ prog[i]) * 1099511628211ull;
		tick++;
		for (auto &p : programs)
			if (p->hash == h && !memcmp(p->op, prog, sizeof p->op)) { p->used = tick; found++; return p->entry ? p.get() : nullptr; }
		const auto t0 = std::chrono::steady_clock::now();
		auto p = std::make_unique<program>();
		memcpy(p->op, prog, sizeof p->op);
		p->hash = h;
		p->used = tick;
		dsp_gen g(p->op, d);
		p->code = g.build(p->table, &p->bytes);
		if (p->code) p->entry = reinterpret_cast<sljit_sw (*)(void *, void *, void *)>(p->code);
		native_words = g.native;
		handed_words = g.handed;
		made++;
		ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		if (programs.size() >= KEEP) {   // the one used longest ago goes
			size_t old = 0;
			for (size_t i = 1; i < programs.size(); i++) if (programs[i]->used < programs[old]->used) old = i;
			if (programs[old]->code) sljit_free_code(programs[old]->code, nullptr);
			programs.erase(programs.begin() + std::ptrdiff_t(old));
		}
		programs.push_back(std::move(p));
		return programs.back()->entry ? programs.back().get() : nullptr;
	}
	// one slice: true if the native code ran it to its end, false if MAME's loop is to run the rest (or all) of it
	bool run(scudsp_cpu_device &d, const uint32_t *prog, uint32_t *data)
	{
		if (changed) { cur = find(d, prog); changed = false; }
		if (!cur) return false;
		runs++;
		DSPM(d, m_update_mul) = 0;
		if (cur->entry(&d, data, cur->table) == 0) return true;
		handed++;
		return false;
	}
};

} // namespace stv

// The SH-2 recompiler. See sh2_rec.h and docs/step5-recomp.md.
//
// One piece of native code for the whole program, a label at every compiled halfword, entered at the one for PC.
// Each instruction does its work, takes its cycles off the count, and goes on: to the next instruction's code
// directly; through the dispatcher when the flow can't be known here (a register branch, or a handler changed PC);
// back to the C loop at the end of the slice, at code without a label, or when the code no longer matches RAM.
//
// Saved registers: S0 the CPU's state (internal_sh2_state), S1 the CPU (sh2::cpu), S2 a delayed branch's target,
// S3 an access's address, S4 a store's value, S5 WRAM-H. Nothing else is kept between instructions.
#include "sh2_rec.h"
// (SLJIT is third_party/sljit here, and in the VF apps, where this file is src/stv/sh2, one folder further up)
#if __has_include("../../third_party/sljit/sljitLir.h")
#include "../../third_party/sljit/sljitLir.h"
#else
#include "../../../third_party/sljit/sljitLir.h"
#endif
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace sh2rec {

using sh2::cpu;
using St = sh2::sh_common_execution::internal_sh2_state;

static inline uint16_t op_at(const uint8_t *ram, uint32_t off) { return uint16_t(ram[off] << 8 | ram[off + 1]); }

// ---- which halfwords are instructions, as the interpreter decodes them (sh_ops.inc) ----

bool valid(uint16_t op)
{
	switch (op >> 12) {
	case 0: {
		const uint32_t x = op & 0x3f;
		return !(x == 0x00 || x == 0x01 || x == 0x10 || x == 0x11 || x == 0x13 || x == 0x20 || x == 0x21 || (x >= 0x30 && x <= 0x33) || (x >= 0x38 && x <= 0x3b));
	}
	case 2: return (op & 15) != 3;
	case 3: return (op & 15) != 1 && (op & 15) != 9;
	case 4: {
		const uint32_t x = op & 0x3f;
		return !(x == 0x0c || x == 0x0d || x == 0x14 || x == 0x1c || x == 0x1d || x == 0x2c || x == 0x2d || (x >= 0x30 && x <= 0x3e));
	}
	case 8: {
		const uint32_t x = (op >> 8) & 15;
		return !(x == 2 || x == 3 || x == 6 || x == 7 || x == 10 || x == 12 || x == 14);
	}
	case 15: return false;
	default: return true;
	}
}

// The flow an opcode has (MAME's decoding: group 0 and 4 by their low 6 bits)
enum Flow { F_NONE, F_BT, F_BF, F_BTS, F_BFS, F_BRA, F_BSR, F_JMP, F_JSR, F_RTS, F_BRAF, F_BSRF, F_RTE, F_OTHER };
static Flow flow(uint16_t op)
{
	switch (op >> 12) {
	case 0:
		switch (op & 0x3f) {
		case 0x03: return F_BSRF;
		case 0x23: return F_BRAF;
		case 0x0b: return F_RTS;
		case 0x2b: return F_RTE;
		case 0x1b: return F_OTHER;   // SLEEP
		default: return F_NONE;
		}
	case 4:
		switch (op & 0x3f) {
		case 0x0b: return F_JSR;
		case 0x2b: return F_JMP;
		default: return F_NONE;
		}
	case 8:
		switch ((op >> 8) & 15) {
		case 9: return F_BT;
		case 11: return F_BF;
		case 13: return F_BTS;
		case 15: return F_BFS;
		default: return F_NONE;
		}
	case 10: return F_BRA;
	case 11: return F_BSR;
	case 12: return ((op >> 8) & 15) == 3 ? F_OTHER : F_NONE;   // TRAPA
	default: return F_NONE;
	}
}
static inline bool delayed(Flow f) { return f == F_BTS || f == F_BFS || f == F_BRA || f == F_BSR || f == F_JMP || f == F_JSR || f == F_RTS || f == F_BRAF || f == F_BSRF || f == F_RTE; }

std::vector<uint32_t> analyse(const uint8_t *ram, const uint32_t *seeds, size_t count)
{
	const uint32_t SIZE = Rec::SIZE, BASE = Rec::BASE;
	std::vector<uint8_t> seen(SIZE / 2, 0);
	std::vector<uint32_t> work;
	for (size_t i = 0; i < count; i++)
		if (seeds[i] - BASE < SIZE && !(seeds[i] & 1)) work.push_back(seeds[i] - BASE);
	auto mark = [&](uint32_t o) { if (o + 2 <= SIZE) seen[o >> 1] = 1; };
	while (!work.empty()) {
		uint32_t o = work.back();
		work.pop_back();
		while (o + 2 <= SIZE && !seen[o >> 1]) {
			const uint16_t op = op_at(ram, o);
			if (!valid(op)) break;
			mark(o);
			const Flow f = flow(op);
			const uint32_t d8 = uint32_t(int32_t(int8_t(op & 0xff)) * 2), d12 = uint32_t(int32_t(int16_t(uint16_t(op << 4))) >> 3);
			if (f == F_BT || f == F_BF) { work.push_back(o + 4 + d8); o += 2; continue; }
			if (delayed(f)) mark(o + 2);   // (its slot, whatever it holds: the pair is made from both)
			if (f == F_BTS || f == F_BFS) { work.push_back(o + 4 + d8); o += 4; continue; }   // (on after the slot, marked above)
			if (f == F_BRA) { work.push_back(o + 4 + d12); break; }
			if (f == F_BSR) { work.push_back(o + 4 + d12); o += 4; continue; }
			if (f == F_JMP || f == F_RTS || f == F_BRAF || f == F_RTE) break;
			if (f == F_JSR || f == F_BSRF) { o += 4; continue; }
			o += 2;
		}
	}
	std::vector<uint32_t> out;
	for (uint32_t h = 0; h < SIZE / 2; h++)
		if (seen[h]) out.push_back(h * 2);
	return out;
}

// ---- what the native code calls ----

namespace {

void SLJIT_FUNC h_step(cpu *c, sljit_u32 a, sljit_u32 op)   // the interpreter's loop body for the instruction at a
{
	c->m_sh2_state->pc = a;
	c->body(uint16_t(op));
}
void SLJIT_FUNC h_exec(cpu *c, sljit_u32 op) { c->execute_one(uint16_t(op)); }   // a handler that touches nothing but registers
sljit_uw SLJIT_FUNC h_label(Rec *r, St *s) { return r->off ? 0 : r->lookup(s->pc); }
void SLJIT_FUNC h_codew(Rec *r, sljit_u32 off, sljit_u32 size) { r->code_written(off, int(size)); }
sljit_u32 SLJIT_FUNC h_r8(cpu *c, sljit_u32 a) { return c->read_byte(a); }
sljit_u32 SLJIT_FUNC h_r16(cpu *c, sljit_u32 a) { return c->read_word(a); }
sljit_u32 SLJIT_FUNC h_r32(cpu *c, sljit_u32 a) { return c->read_long(a); }
void SLJIT_FUNC h_w8(cpu *c, sljit_u32 a, sljit_u32 v) { c->write_byte(a, uint8_t(v)); }
void SLJIT_FUNC h_w16(cpu *c, sljit_u32 a, sljit_u32 v) { c->write_word(a, uint16_t(v)); }
void SLJIT_FUNC h_w32(cpu *c, sljit_u32 a, sljit_u32 v) { c->write_long(a, v); }

const bool ALL_CALLS = getenv("STV_REC_CALLS") != nullptr;   // testing: every instruction through the interpreter's loop body

} // namespace

struct Gen
{
	sljit_compiler *C = nullptr;
	Rec &rec;
	const uint8_t *ram;
	std::vector<sljit_label *> lab;
	std::vector<std::pair<sljit_jump *, uint32_t>> to_label;   // (jump, offset)
	std::map<uint64_t, std::vector<sljit_jump *>> exits;       // (pc | delay << 32): leave with that PC (and m_delay)
	std::vector<sljit_jump *> to_ret, to_dispatch;
	size_t natives = 0;
	uint32_t next_emit = ~0u;   // the offset whose code comes right after this instruction's

	static constexpr uint32_t BASE = Rec::BASE, SIZE = Rec::SIZE;
	const sljit_sw o_r = offsetof(St, r), o_pc = offsetof(St, pc), o_pr = offsetof(St, pr), o_sr = offsetof(St, sr),
		o_gbr = offsetof(St, gbr), o_vbr = offsetof(St, vbr), o_mach = offsetof(St, mach), o_macl = offsetof(St, macl),
		o_ic = offsetof(St, icount), o_delay = offsetof(St, m_delay);

	Gen(Rec &r, const uint8_t *m) : rec(r), ram(m) {}

	bool compiled(uint32_t o) const { return o < SIZE && !(o & 1) && rec.codemap[o >> 1]; }

	// where PC is when the instruction runs: its address + 2, or in a delay slot the branch's target (static or S2)
	struct Ctx
	{
		uint32_t a = 0;        // the instruction's address
		bool slot = false, dyn = false;
		uint32_t t = 0;        // the target (slot, static)
		bool stored = false;   // it stores (a store can change code: the native code may have to stop)
		int extra = 0;         // its handler's own cycles, past the loop's one
	};

	// ---- state ----
	void ld(sljit_s32 R, sljit_sw off) { sljit_emit_op1(C, SLJIT_MOV_U32, R, 0, SLJIT_MEM1(SLJIT_S0), off); }
	void st(sljit_sw off, sljit_s32 R) { sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), off, R, 0); }
	void sti(sljit_sw off, uint32_t v) { sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), off, SLJIT_IMM, sljit_sw(int32_t(v))); }
	void ldr(sljit_s32 R, int i) { ld(R, o_r + 4 * i); }
	void str(int i, sljit_s32 R) { st(o_r + 4 * i, R); }
	void imm(sljit_s32 R, uint32_t v) { sljit_emit_op1(C, SLJIT_MOV_U32, R, 0, SLJIT_IMM, sljit_sw(v)); }
	void op2(sljit_s32 o, sljit_s32 D, sljit_s32 A, sljit_s32 B) { sljit_emit_op2(C, o, D, 0, A, 0, B, 0); }
	void op2i(sljit_s32 o, sljit_s32 D, sljit_s32 A, uint32_t v) { sljit_emit_op2(C, o, D, 0, A, 0, SLJIT_IMM, sljit_sw(int32_t(v))); }
	void call(sljit_s32 types, void *fn) { sljit_emit_icall(C, SLJIT_CALL, types, SLJIT_IMM, SLJIT_FUNC_ADDR(fn)); }
	// T from R (0 or 1); uses R3
	void set_t(sljit_s32 R)
	{
		ld(SLJIT_R3, o_sr);
		op2i(SLJIT_AND32, SLJIT_R3, SLJIT_R3, ~1u);
		op2(SLJIT_OR32, SLJIT_R3, SLJIT_R3, R);
		st(o_sr, SLJIT_R3);
	}
	// T from a flag the last op set
	void t_flag(sljit_s32 type)
	{
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R2, 0, type);
		set_t(SLJIT_R2);
	}
	void store_pc(const Ctx &x)
	{
		if (!x.slot) sti(o_pc, x.a + 2);
		else if (!x.dyn) sti(o_pc, x.t);
		else st(o_pc, SLJIT_S2);
	}

	// ---- leaving, and going on ----
	void exit_jump(sljit_jump *j, uint32_t pc, uint32_t delay = 0) { exits[uint64_t(pc) | uint64_t(delay) << 32].push_back(j); }
	void exit_to(uint32_t pc) { exit_jump(sljit_emit_jump(C, SLJIT_JUMP), pc); }
	// on to the code at offset o, or out with PC there; last: nothing more of this instruction's code follows, so
	// the next instruction's code can simply follow on
	void goto_off(uint32_t o, bool last = true)
	{
		if (compiled(o)) {
			if (o != next_emit || !last) to_label.push_back({ sljit_emit_jump(C, SLJIT_JUMP), o });
		} else exit_to(BASE + o);
	}
	void go(uint32_t pc, bool last = true)   // on to pc's code, or out with PC = pc
	{
		if (pc - BASE < SIZE) goto_off(pc - BASE, last);
		else exit_to(pc);
	}
	// cycles off the count (R0 = the count after)
	void cyc(int n)
	{
		ld(SLJIT_R0, o_ic);
		op2i(SLJIT_SUB32, SLJIT_R0, SLJIT_R0, uint32_t(n));
		st(o_ic, SLJIT_R0);
	}
	sljit_jump *if_end() { return sljit_emit_cmp(C, SLJIT_SIG_LESS_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0); }
	sljit_jump *if_off()
	{
		sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_R1, 0, SLJIT_MEM0(), sljit_sw(&rec.off));
		return sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0);
	}
	// After a native instruction at x.a (not in a slot): its cycles, the slice's end, the code changed by a store
	void fin(const Ctx &x)
	{
		cyc(1 + x.extra);
		exit_jump(if_end(), x.a + 2);
		if (x.stored) exit_jump(if_off(), x.a + 2);
		go(x.a + 2);
	}
	// After the interpreter's handler (PC and m_delay are the state's)
	void tail_dynamic(uint32_t next)
	{
		ld(SLJIT_R0, o_ic);
		to_ret.push_back(if_end());
		ld(SLJIT_R0, o_delay);
		to_ret.push_back(sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0));
		to_ret.push_back(if_off());
		ld(SLJIT_R0, o_pc);
		if (next == ~0u) {
			to_dispatch.push_back(sljit_emit_jump(C, SLJIT_JUMP));
			return;
		}
		to_dispatch.push_back(sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, sljit_sw(int32_t(next))));
		if (compiled(next - BASE)) goto_off(next - BASE);
		else to_ret.push_back(sljit_emit_jump(C, SLJIT_JUMP));
	}
	void helper(uint32_t a, uint16_t op)
	{
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S1, 0);
		imm(SLJIT_R1, a);
		imm(SLJIT_R2, op);
		call(SLJIT_ARGS3V(P, 32, 32), (void *)h_step);
	}

	// ---- memory: WRAM-H directly (the board's own rule), else the CPU's read and write (its area mask, the bus) ----
	// Address in S3. Loads: the value in R0, sign-extended (every SH-2 byte and word load is)
	void load(const Ctx &x, int size)
	{
		op2i(SLJIT_AND32, SLJIT_R0, SLJIT_S3, 0xDE000000u | uint32_t(size - 1));
		sljit_jump *slow = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0x06000000);
		op2i(SLJIT_AND, SLJIT_R1, SLJIT_S3, 0xFFFFF);
		if (size == 4) {
			sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0);
			sljit_emit_op1(C, SLJIT_REV32, SLJIT_R0, 0, SLJIT_R0, 0);
		} else if (size == 2) {
			sljit_emit_op1(C, SLJIT_MOV_U16, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0);
			sljit_emit_op1(C, SLJIT_REV32_S16, SLJIT_R0, 0, SLJIT_R0, 0);
		} else
			sljit_emit_op1(C, SLJIT_MOV32_S8, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0);
		sljit_jump *done = sljit_emit_jump(C, SLJIT_JUMP);
		sljit_set_label(slow, sljit_emit_label(C));
		store_pc(x);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S1, 0);
		sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_S3, 0);
		call(SLJIT_ARGS2(32, P, 32), size == 4 ? (void *)h_r32 : size == 2 ? (void *)h_r16 : (void *)h_r8);
		if (size == 2) sljit_emit_op1(C, SLJIT_MOV32_S16, SLJIT_R0, 0, SLJIT_R0, 0);
		if (size == 1) sljit_emit_op1(C, SLJIT_MOV32_S8, SLJIT_R0, 0, SLJIT_R0, 0);
		sljit_set_label(done, sljit_emit_label(C));
	}
	// Address in S3, value in S4
	void store(Ctx &x, int size)
	{
		x.stored = true;
		op2i(SLJIT_AND32, SLJIT_R0, SLJIT_S3, 0xDE000000u | uint32_t(size - 1));
		sljit_jump *slow = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0x06000000);
		op2i(SLJIT_AND, SLJIT_R1, SLJIT_S3, 0xFFFFF);
		if (size == 4) {
			sljit_emit_op1(C, SLJIT_REV32, SLJIT_R0, 0, SLJIT_S4, 0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0, SLJIT_R0, 0);
		} else if (size == 2) {
			sljit_emit_op1(C, SLJIT_REV32_U16, SLJIT_R0, 0, SLJIT_S4, 0);
			sljit_emit_op1(C, SLJIT_MOV_U16, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0, SLJIT_R0, 0);
		} else
			sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_MEM2(SLJIT_S5, SLJIT_R1), 0, SLJIT_S4, 0);
		// a store to compiled code: the runtime is told (and the native code may have to stop: fin's check)
		op2i(SLJIT_LSHR, SLJIT_R1, SLJIT_R1, 1);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R2, 0, SLJIT_IMM, sljit_sw(rec.codemap.data()));
		sljit_emit_op1(C, size == 4 ? SLJIT_MOV_U16 : SLJIT_MOV_U8, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_R2, SLJIT_R1), 0);
		sljit_jump *hit = sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
		sljit_jump *done = sljit_emit_jump(C, SLJIT_JUMP);
		sljit_set_label(hit, sljit_emit_label(C));
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, sljit_sw(&rec));
		op2i(SLJIT_AND32, SLJIT_R1, SLJIT_S3, 0xFFFFF);
		imm(SLJIT_R2, uint32_t(size));
		call(SLJIT_ARGS3V(P, 32, 32), (void *)h_codew);
		sljit_jump *done2 = sljit_emit_jump(C, SLJIT_JUMP);
		sljit_set_label(slow, sljit_emit_label(C));
		store_pc(x);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S1, 0);
		sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_S3, 0);
		sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R2, 0, SLJIT_S4, 0);
		call(SLJIT_ARGS3V(P, 32, 32), size == 4 ? (void *)h_w32 : size == 2 ? (void *)h_w16 : (void *)h_w8);
		sljit_label *l = sljit_emit_label(C);
		sljit_set_label(done, l);
		sljit_set_label(done2, l);
	}
	void ea_r(int r, uint32_t add)   // S3 = R[r] + add
	{
		ld(SLJIT_S3, o_r + 4 * r);
		if (add) op2i(SLJIT_ADD32, SLJIT_S3, SLJIT_S3, add);
	}
	void ea_rr(int a, int b)   // S3 = R[a] + R[b]
	{
		ldr(SLJIT_S3, a);
		ldr(SLJIT_R0, b);
		op2(SLJIT_ADD32, SLJIT_S3, SLJIT_S3, SLJIT_R0);
	}
	void ea_gbr(uint32_t add)
	{
		ld(SLJIT_S3, o_gbr);
		if (add) op2i(SLJIT_ADD32, SLJIT_S3, SLJIT_S3, add);
	}
	void val_r(int r) { ldr(SLJIT_S4, r); }
	void val_s(sljit_sw off) { ld(SLJIT_S4, off); }
	void pure(uint16_t op)   // the handler, called with the opcode (no memory, PC or flow in it)
	{
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S1, 0);
		imm(SLJIT_R1, op);
		call(SLJIT_ARGS2V(P, 32), (void *)h_exec);
	}

	// ---- the instructions done here: their work only (fin or the branch adds the cycles and the flow). False, with
	// nothing emitted, for those that go through the interpreter's loop body instead.
	bool body(uint16_t op, Ctx &x)
	{
		const int n = (op >> 8) & 15, m = (op >> 4) & 15;
		const uint32_t i8 = op & 0xff, d4 = op & 15;
		auto rr = [&](sljit_s32 o) { ldr(SLJIT_R0, n); ldr(SLJIT_R1, m); op2(o, SLJIT_R0, SLJIT_R0, SLJIT_R1); str(n, SLJIT_R0); return true; };
		auto cmp_rr = [&](sljit_s32 set, sljit_s32 type) {   // T = Rn ? Rm
			ldr(SLJIT_R0, n); ldr(SLJIT_R1, m);
			sljit_emit_op2u(C, SLJIT_SUB32 | set, SLJIT_R0, 0, SLJIT_R1, 0);
			t_flag(type);
			return true;
		};
		auto load_to = [&](int size, int r) { load(x, size); str(r, SLJIT_R0); return true; };
		auto mov_from = [&](sljit_sw off) { ld(SLJIT_R0, off); str(n, SLJIT_R0); return true; };
		auto mov_to = [&](sljit_sw off) { ldr(SLJIT_R0, n); st(off, SLJIT_R0); return true; };
		auto push = [&](sljit_sw off, int extra) {   // STS.L / STC.L: Rn -= 4, then the store
			ldr(SLJIT_S3, n); op2i(SLJIT_SUB32, SLJIT_S3, SLJIT_S3, 4); str(n, SLJIT_S3);
			val_s(off); store(x, 4); x.extra = extra; return true;
		};
		auto pop = [&](sljit_sw off, int extra) {    // LDS.L / LDC.L: the load, then Rn += 4
			ldr(SLJIT_S3, n); load(x, 4); st(off, SLJIT_R0);
			op2i(SLJIT_ADD32, SLJIT_S3, SLJIT_S3, 4); str(n, SLJIT_S3); x.extra = extra; return true;
		};
		auto shift_t = [&](bool left, bool arith) {   // SHLL/SHAL, SHLR, SHAR: T = the bit shifted out
			ldr(SLJIT_R0, n);
			op2i(SLJIT_LSHR32, SLJIT_R2, SLJIT_R0, left ? 31 : 0);
			if (!left) op2i(SLJIT_AND32, SLJIT_R2, SLJIT_R0, 1);
			op2i(left ? SLJIT_SHL32 : arith ? SLJIT_ASHR32 : SLJIT_LSHR32, SLJIT_R0, SLJIT_R0, 1);
			str(n, SLJIT_R0);
			set_t(SLJIT_R2);
			return true;
		};
		auto shift = [&](sljit_s32 o, uint32_t k) { ldr(SLJIT_R0, n); op2i(o, SLJIT_R0, SLJIT_R0, k); str(n, SLJIT_R0); return true; };
		switch (op >> 12) {
		case 0:
			switch (op & 0x3f) {
			case 0x02: return mov_from(o_sr);
			case 0x12: return mov_from(o_gbr);
			case 0x22: return mov_from(o_vbr);
			case 0x0a: return mov_from(o_mach);
			case 0x1a: return mov_from(o_macl);
			case 0x2a: return mov_from(o_pr);
			case 0x04: case 0x14: case 0x24: case 0x34: ea_rr(n, 0); val_r(m); store(x, 1); return true;
			case 0x05: case 0x15: case 0x25: case 0x35: ea_rr(n, 0); val_r(m); store(x, 2); return true;
			case 0x06: case 0x16: case 0x26: case 0x36: ea_rr(n, 0); val_r(m); store(x, 4); return true;
			case 0x0c: case 0x1c: case 0x2c: case 0x3c: ea_rr(m, 0); return load_to(1, n);
			case 0x0d: case 0x1d: case 0x2d: case 0x3d: ea_rr(m, 0); return load_to(2, n);
			case 0x0e: case 0x1e: case 0x2e: case 0x3e: ea_rr(m, 0); return load_to(4, n);
			case 0x07: case 0x17: case 0x27: case 0x37:   // MUL.L
				ldr(SLJIT_R0, n); ldr(SLJIT_R1, m); op2(SLJIT_MUL32, SLJIT_R0, SLJIT_R0, SLJIT_R1); st(o_macl, SLJIT_R0);
				x.extra = 1; return true;
			case 0x08: imm(SLJIT_R2, 0); set_t(SLJIT_R2); return true;   // CLRT
			case 0x18: imm(SLJIT_R2, 1); set_t(SLJIT_R2); return true;   // SETT
			case 0x28: sti(o_mach, 0); sti(o_macl, 0); return true;      // CLRMAC
			case 0x09: return true;                                      // NOP
			case 0x19: ld(SLJIT_R0, o_sr); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, ~uint32_t(SH_M | SH_Q | SH_T)); st(o_sr, SLJIT_R0); return true;   // DIV0U
			case 0x29: ld(SLJIT_R0, o_sr); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, 1); str(n, SLJIT_R0); return true;   // MOVT
			default: return false;
			}
		case 1: ea_r(n, d4 * 4); val_r(m); store(x, 4); return true;   // MOV.L Rm,@(disp,Rn)
		case 2:
			switch (op & 15) {
			case 0: ea_r(n, 0); val_r(m); store(x, 1); return true;
			case 1: ea_r(n, 0); val_r(m); store(x, 2); return true;
			case 2: ea_r(n, 0); val_r(m); store(x, 4); return true;
			case 4: case 5: case 6: {   // MOV.x Rm,@-Rn: the value first, then Rn -= size, then the store
				const int size = (op & 15) == 4 ? 1 : (op & 15) == 5 ? 2 : 4;
				val_r(m);
				ldr(SLJIT_S3, n); op2i(SLJIT_SUB32, SLJIT_S3, SLJIT_S3, uint32_t(size)); str(n, SLJIT_S3);
				store(x, size);
				return true;
			}
			case 7: pure(op); return true;   // DIV0S
			case 8: ldr(SLJIT_R0, n); ldr(SLJIT_R1, m); sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R1, 0); t_flag(SLJIT_ZERO); return true;   // TST
			case 9: return rr(SLJIT_AND32);
			case 10: return rr(SLJIT_XOR32);
			case 11: return rr(SLJIT_OR32);
			case 12: pure(op); return true;   // CMP/STR
			case 13:   // XTRCT
				ldr(SLJIT_R0, n); ldr(SLJIT_R1, m);
				op2i(SLJIT_LSHR32, SLJIT_R0, SLJIT_R0, 16); op2i(SLJIT_SHL32, SLJIT_R1, SLJIT_R1, 16);
				op2(SLJIT_OR32, SLJIT_R0, SLJIT_R0, SLJIT_R1); str(n, SLJIT_R0); return true;
			case 14: case 15:   // MULU.W, MULS.W
				ldr(SLJIT_R0, n); ldr(SLJIT_R1, m);
				sljit_emit_op1(C, (op & 15) == 14 ? SLJIT_MOV32_U16 : SLJIT_MOV32_S16, SLJIT_R0, 0, SLJIT_R0, 0);
				sljit_emit_op1(C, (op & 15) == 14 ? SLJIT_MOV32_U16 : SLJIT_MOV32_S16, SLJIT_R1, 0, SLJIT_R1, 0);
				op2(SLJIT_MUL32, SLJIT_R0, SLJIT_R0, SLJIT_R1); st(o_macl, SLJIT_R0); return true;
			default: return false;
			}
		case 3:
			switch (op & 15) {
			case 0: ldr(SLJIT_R0, n); ldr(SLJIT_R1, m); sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R1, 0); t_flag(SLJIT_EQUAL); return true;
			case 2: return cmp_rr(SLJIT_SET_LESS, SLJIT_GREATER_EQUAL);            // CMP/HS
			case 3: return cmp_rr(SLJIT_SET_SIG_LESS, SLJIT_SIG_GREATER_EQUAL);    // CMP/GE
			case 6: return cmp_rr(SLJIT_SET_GREATER, SLJIT_GREATER);               // CMP/HI
			case 7: return cmp_rr(SLJIT_SET_SIG_GREATER, SLJIT_SIG_GREATER);       // CMP/GT
			case 8: return rr(SLJIT_SUB32);
			case 12: return rr(SLJIT_ADD32);
			case 4: case 10: case 11: case 14: case 15: pure(op); return true;     // DIV1, SUBC, SUBV, ADDC, ADDV
			case 5: case 13: pure(op); x.extra = 0; return true;                   // DMULU, DMULS (their cycle is the handler's)
			default: return false;
			}
		case 4:
			switch (op & 0x3f) {
			case 0x00: case 0x20: return shift_t(true, false);   // SHLL, SHAL
			case 0x01: return shift_t(false, false);             // SHLR
			case 0x21: return shift_t(false, true);              // SHAR
			case 0x04: case 0x05: {                              // ROTL, ROTR
				const bool l = (op & 0x3f) == 0x04;
				ldr(SLJIT_R0, n);
				if (l) op2i(SLJIT_LSHR32, SLJIT_R2, SLJIT_R0, 31); else op2i(SLJIT_AND32, SLJIT_R2, SLJIT_R0, 1);
				op2i(l ? SLJIT_SHL32 : SLJIT_LSHR32, SLJIT_R1, SLJIT_R0, 1);
				op2i(l ? SLJIT_LSHR32 : SLJIT_SHL32, SLJIT_R0, SLJIT_R0, 31);
				op2(SLJIT_OR32, SLJIT_R0, SLJIT_R0, SLJIT_R1);
				str(n, SLJIT_R0);
				set_t(SLJIT_R2);
				return true;
			}
			case 0x24: case 0x25: pure(op); return true;   // ROTCL, ROTCR
			case 0x08: return shift(SLJIT_SHL32, 2);
			case 0x18: return shift(SLJIT_SHL32, 8);
			case 0x28: return shift(SLJIT_SHL32, 16);
			case 0x09: return shift(SLJIT_LSHR32, 2);
			case 0x19: return shift(SLJIT_LSHR32, 8);
			case 0x29: return shift(SLJIT_LSHR32, 16);
			case 0x02: return push(o_mach, 0);
			case 0x12: return push(o_macl, 0);
			case 0x22: return push(o_pr, 0);
			case 0x03: return push(o_sr, 1);
			case 0x13: return push(o_gbr, 1);
			case 0x23: return push(o_vbr, 1);
			case 0x06: return pop(o_mach, 0);
			case 0x16: return pop(o_macl, 0);
			case 0x26: return pop(o_pr, 0);
			case 0x17: return pop(o_gbr, 2);
			case 0x27: return pop(o_vbr, 2);
			case 0x0a: return mov_to(o_mach);
			case 0x1a: return mov_to(o_macl);
			case 0x2a: return mov_to(o_pr);
			case 0x1e: return mov_to(o_gbr);
			case 0x2e: return mov_to(o_vbr);
			case 0x10:   // DT
				ldr(SLJIT_R0, n);
				op2i(SLJIT_SUB32, SLJIT_R0, SLJIT_R0, 1);
				str(n, SLJIT_R0);
				sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, 0);
				t_flag(SLJIT_ZERO);
				return true;
			case 0x11: ldr(SLJIT_R0, n); sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_SIG_LESS, SLJIT_R0, 0, SLJIT_IMM, 0); t_flag(SLJIT_SIG_GREATER_EQUAL); return true;   // CMP/PZ
			case 0x15: ldr(SLJIT_R0, n); sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_SIG_GREATER, SLJIT_R0, 0, SLJIT_IMM, 0); t_flag(SLJIT_SIG_GREATER); return true;    // CMP/PL
			default: return false;
			}
		case 5: ea_r(m, d4 * 4); return load_to(4, n);   // MOV.L @(disp,Rm),Rn
		case 6:
			switch (op & 15) {
			case 0: case 1: case 2: ea_r(m, 0); return load_to((op & 15) == 0 ? 1 : (op & 15) == 1 ? 2 : 4, n);
			case 3: ldr(SLJIT_R0, m); str(n, SLJIT_R0); return true;
			case 4: case 5: case 6: {   // MOV.x @Rm+,Rn
				const int size = (op & 15) == 4 ? 1 : (op & 15) == 5 ? 2 : 4;
				ea_r(m, 0);
				load(x, size);
				str(n, SLJIT_R0);
				if (n != m) { op2i(SLJIT_ADD32, SLJIT_S3, SLJIT_S3, uint32_t(size)); str(m, SLJIT_S3); }
				return true;
			}
			case 7: ldr(SLJIT_R0, m); op2i(SLJIT_XOR32, SLJIT_R0, SLJIT_R0, ~0u); str(n, SLJIT_R0); return true;   // NOT
			case 8:   // SWAP.B
				ldr(SLJIT_R0, m);
				op2i(SLJIT_AND32, SLJIT_R1, SLJIT_R0, 0xffff0000u);
				op2i(SLJIT_AND32, SLJIT_R2, SLJIT_R0, 0xff); op2i(SLJIT_SHL32, SLJIT_R2, SLJIT_R2, 8);
				op2(SLJIT_OR32, SLJIT_R1, SLJIT_R1, SLJIT_R2);
				op2i(SLJIT_LSHR32, SLJIT_R0, SLJIT_R0, 8); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, 0xff);
				op2(SLJIT_OR32, SLJIT_R0, SLJIT_R0, SLJIT_R1);
				str(n, SLJIT_R0); return true;
			case 9:   // SWAP.W
				ldr(SLJIT_R0, m);
				op2i(SLJIT_LSHR32, SLJIT_R1, SLJIT_R0, 16); op2i(SLJIT_SHL32, SLJIT_R0, SLJIT_R0, 16);
				op2(SLJIT_OR32, SLJIT_R0, SLJIT_R0, SLJIT_R1); str(n, SLJIT_R0); return true;
			case 10: pure(op); return true;   // NEGC
			case 11: ldr(SLJIT_R0, m); sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R0, 0, SLJIT_IMM, 0, SLJIT_R0, 0); str(n, SLJIT_R0); return true;   // NEG
			case 12: ldr(SLJIT_R0, m); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, 0xff); str(n, SLJIT_R0); return true;
			case 13: ldr(SLJIT_R0, m); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, 0xffff); str(n, SLJIT_R0); return true;
			case 14: ldr(SLJIT_R0, m); sljit_emit_op1(C, SLJIT_MOV32_S8, SLJIT_R0, 0, SLJIT_R0, 0); str(n, SLJIT_R0); return true;
			default: ldr(SLJIT_R0, m); sljit_emit_op1(C, SLJIT_MOV32_S16, SLJIT_R0, 0, SLJIT_R0, 0); str(n, SLJIT_R0); return true;
			}
		case 7: ldr(SLJIT_R0, n); op2i(SLJIT_ADD32, SLJIT_R0, SLJIT_R0, uint32_t(int32_t(int8_t(i8)))); str(n, SLJIT_R0); return true;   // ADD #imm
		case 8:
			switch (n) {
			case 0: ea_r(m, d4); ldr(SLJIT_S4, 0); store(x, 1); return true;         // MOV.B R0,@(disp,Rn)
			case 1: ea_r(m, d4 * 2); ldr(SLJIT_S4, 0); store(x, 2); return true;     // MOV.W R0,@(disp,Rn)
			case 4: ea_r(m, d4); return load_to(1, 0);
			case 5: ea_r(m, d4 * 2); return load_to(2, 0);
			case 8:   // CMP/EQ #imm,R0
				ldr(SLJIT_R0, 0);
				sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, sljit_sw(int32_t(int8_t(i8))));
				t_flag(SLJIT_EQUAL);
				return true;
			default: return false;
			}
		case 9:   // MOV.W @(disp,PC),Rn (PC is the target in a slot: the handler)
			if (x.slot) return false;
			imm(SLJIT_S3, x.a + 4 + i8 * 2);
			return load_to(2, n);
		case 12:
			switch (n) {
			case 0: ea_gbr(i8); ldr(SLJIT_S4, 0); store(x, 1); return true;
			case 1: ea_gbr(i8 * 2); ldr(SLJIT_S4, 0); store(x, 2); return true;
			case 2: ea_gbr(i8 * 4); ldr(SLJIT_S4, 0); store(x, 4); return true;
			case 4: ea_gbr(i8); return load_to(1, 0);
			case 5: ea_gbr(i8 * 2); return load_to(2, 0);
			case 6: ea_gbr(i8 * 4); return load_to(4, 0);
			case 7:   // MOVA
				if (x.slot) return false;
				imm(SLJIT_R0, ((x.a + 4) & ~3u) + i8 * 4); str(0, SLJIT_R0); return true;
			case 8: ldr(SLJIT_R0, 0); sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, sljit_sw(i8)); t_flag(SLJIT_ZERO); return true;   // TST #imm
			case 9: ldr(SLJIT_R0, 0); op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, i8); str(0, SLJIT_R0); return true;
			case 10: ldr(SLJIT_R0, 0); op2i(SLJIT_XOR32, SLJIT_R0, SLJIT_R0, i8); str(0, SLJIT_R0); return true;
			case 11: ldr(SLJIT_R0, 0); op2i(SLJIT_OR32, SLJIT_R0, SLJIT_R0, i8); str(0, SLJIT_R0); x.extra = 2; return true;   // OR #imm (MAME takes 2 more)
			default: return false;
			}
		case 13:   // MOV.L @(disp,PC),Rn
			if (x.slot) return false;
			imm(SLJIT_S3, ((x.a + 4) & ~3u) + i8 * 4);
			return load_to(4, n);
		case 14: imm(SLJIT_R0, uint32_t(int32_t(int8_t(i8)))); str(n, SLJIT_R0); return true;   // MOV #imm
		default: return false;
		}
	}

	// A delayed branch and its slot, as one: the target (static t, or in S2), PR for a call, the branch's cycles, the
	// slice's end between the two, the slot, its cycles, the slice's end, then on to the target
	void pair(uint32_t a, Flow f, uint32_t t, bool dyn, int extra)
	{
		cyc(1 + extra);
		// (a register target of 0 is no branch at all to MAME's loop: m_delay = 0 means none pending, so the slot
		// runs as a plain instruction and the flow goes on after it)
		sljit_jump *zero = dyn ? sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_S2, 0, SLJIT_IMM, 0) : nullptr;
		pair_on(a, t, dyn);
		if (zero) {
			sljit_set_label(zero, sljit_emit_label(C));
			exit_jump(if_end(), a + 2);
			go(a + 2);
		}
	}
	void pair_on(uint32_t a, uint32_t t, bool dyn)
	{
		const bool more = dyn;   // (the zero case's code follows this)
		if (!dyn) exit_jump(if_end(), a + 2, t);
		else {
			sljit_jump *on = sljit_emit_cmp(C, SLJIT_SIG_GREATER | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
			sti(o_pc, a + 2);
			st(o_delay, SLJIT_S2);
			to_ret.push_back(sljit_emit_jump(C, SLJIT_JUMP));
			sljit_set_label(on, sljit_emit_label(C));
		}
		const uint16_t sop = op_at(ram, a + 2 - BASE);
		Ctx x;
		x.a = a + 2;
		x.slot = true;
		x.dyn = dyn;
		x.t = t;
		const Flow sf = flow(sop);
		if (!ALL_CALLS && (sf == F_NONE) && body(sop, x)) {
			natives++;
			cyc(1 + x.extra);
			if (!dyn) {
				exit_jump(if_end(), t);
				if (x.stored) exit_jump(if_off(), t);
				go(t, !more);
			} else {
				st(o_pc, SLJIT_S2);
				to_ret.push_back(if_end());
				if (x.stored) to_ret.push_back(if_off());
				to_dispatch.push_back(sljit_emit_jump(C, SLJIT_JUMP));
			}
			return;
		}
		// the slot through the interpreter's loop body, with m_delay set as the interpreter has it
		if (dyn) st(o_delay, SLJIT_S2);
		else sti(o_delay, t);
		helper(a + 2, sop);
		tail_dynamic(~0u);
	}

	void insn(uint32_t o)
	{
		const uint32_t a = BASE + o;
		const uint16_t op = op_at(ram, o);
		const Flow f = ALL_CALLS ? F_OTHER : flow(op);
		const uint32_t d8 = uint32_t(int32_t(int8_t(op & 0xff)) * 2), d12 = uint32_t(int32_t(int16_t(uint16_t(op << 4))) >> 3);
		const int n = (op >> 8) & 15;
		auto t_is = [&](bool want) {   // a jump taken when T is want
			ld(SLJIT_R0, o_sr);
			op2i(SLJIT_AND32, SLJIT_R0, SLJIT_R0, 1);
			return sljit_emit_cmp(C, want ? SLJIT_NOT_EQUAL : SLJIT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
		};
		switch (f) {
		case F_NONE: {
			Ctx x;
			x.a = a;
			if (body(op, x)) {
				natives++;
				fin(x);
				return;
			}
			break;
		}
		case F_BT: case F_BF: {   // not delayed: taken, 2 more cycles
			natives++;
			sljit_jump *taken = t_is(f == F_BT);
			cyc(1);
			exit_jump(if_end(), a + 2);
			go(a + 2, false);
			sljit_set_label(taken, sljit_emit_label(C));
			cyc(3);
			exit_jump(if_end(), a + 4 + d8);
			go(a + 4 + d8);
			return;
		}
		case F_BTS: case F_BFS: {
			natives++;
			sljit_jump *taken = t_is(f == F_BTS);
			cyc(1);
			exit_jump(if_end(), a + 2);
			go(a + 2, false);   // (the slot runs as a plain instruction)
			sljit_set_label(taken, sljit_emit_label(C));
			pair(a, f, a + 4 + d8, false, 1);
			return;
		}
		case F_BRA: natives++; pair(a, f, a + 4 + d12, false, 1); return;
		case F_BSR: natives++; sti(o_pr, a + 4); pair(a, f, a + 4 + d12, false, 1); return;
		case F_JMP: natives++; ldr(SLJIT_S2, n); pair(a, f, 0, true, 0); return;
		case F_JSR: natives++; sti(o_pr, a + 4); ldr(SLJIT_S2, n); pair(a, f, 0, true, 1); return;
		case F_RTS: natives++; ld(SLJIT_S2, o_pr); pair(a, f, 0, true, 1); return;
		case F_BRAF: case F_BSRF:
			natives++;
			if (f == F_BSRF) sti(o_pr, a + 4);
			ldr(SLJIT_S2, n);
			op2i(SLJIT_ADD32, SLJIT_S2, SLJIT_S2, a + 4);
			pair(a, f, 0, true, 1);
			return;
		default:
			break;
		}
		// everything else: the interpreter's loop body for it, then wherever it left PC
		helper(a, op);
		tail_dynamic(a + 2);
	}

	bool build(const std::vector<uint32_t> &list)
	{
		C = sljit_create_compiler(nullptr);
		if (!C) return false;
		lab.assign(SIZE / 2, nullptr);
		// entry(state, cpu, label): WRAM-H's base in S5, then straight to the instruction's code
		sljit_emit_enter(C, 0, SLJIT_ARGS3V(P, P, W), 4, 6, 0);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_S2, 0);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_S5, 0, SLJIT_IMM, sljit_sw(rec.ram));
		sljit_emit_ijump(C, SLJIT_JUMP, SLJIT_R0, 0);
		for (size_t i = 0; i < list.size(); i++) {
			const uint32_t o = list[i];
			next_emit = i + 1 < list.size() ? list[i + 1] : ~0u;
			lab[o >> 1] = sljit_emit_label(C);
			insn(o);
		}
		// the out-of-line pieces
		sljit_label *ret = sljit_emit_label(C);
		sljit_emit_return_void(C);
		sljit_label *dispatch = sljit_emit_label(C);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, sljit_sw(&rec));
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_S0, 0);
		call(SLJIT_ARGS2(W, P, P), (void *)h_label);
		sljit_jump *none = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
		sljit_emit_ijump(C, SLJIT_JUMP, SLJIT_R0, 0);
		sljit_set_label(none, ret);
		for (auto &[key, jumps] : exits) {
			sljit_label *l = sljit_emit_label(C);
			for (sljit_jump *j : jumps) sljit_set_label(j, l);
			sti(o_pc, uint32_t(key));
			if (key >> 32) sti(o_delay, uint32_t(key >> 32));
			sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), ret);
		}
		for (sljit_jump *j : to_ret) sljit_set_label(j, ret);
		for (sljit_jump *j : to_dispatch) sljit_set_label(j, dispatch);
		for (auto &[j, o] : to_label) sljit_set_label(j, lab[o >> 1]);
		void *code = sljit_generate_code(C, 0, nullptr);
		if (!code) {
			sljit_free_compiler(C);
			return false;
		}
		code_bytes = sljit_get_generated_code_size(C);
		labels.assign(SIZE / 2, 0);
		for (uint32_t o : list) labels[o >> 1] = sljit_get_label_addr(lab[o >> 1]);
		sljit_free_compiler(C);
		result = code;
		return true;
	}
	void *result = nullptr;
	size_t code_bytes = 0;
	std::vector<uintptr_t> labels;
};

Rec::Rec() = default;

Rec::~Rec()
{
	if (report && getenv("STV_REC_STATS") && builds)   // what ran natively, and what the interpreter ran instead
		fprintf(stderr, "SH-2 recompiler: %llu entries into native code; the interpreter ran %llu instructions while the code was off, "
				"%llu in a delay slot or with an interrupt check pending, %llu with no code (%zu WRAM-H addresses); made %llu times\n",
				(unsigned long long)entries, (unsigned long long)steps_off, (unsigned long long)steps_delay, (unsigned long long)steps_unmapped,
				unmapped.size(), (unsigned long long)builds);
	if (report && stats_on && !unmapped_n.empty()) {   // the WRAM-H addresses the interpreter ran most for want of code
		std::vector<std::pair<uint32_t, uint32_t>> v;
		for (uint32_t h = 0; h < unmapped_n.size(); h++) if (unmapped_n[h]) v.push_back({ unmapped_n[h], BASE + h * 2 });
		std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.first > b.first; });
		fprintf(stderr, "SH-2 recompiler: %llu outside WRAM-H; most run without code:", (unsigned long long)steps_outside);
		for (size_t i = 0; i < v.size() && i < 24; i++) fprintf(stderr, " %08X:%u", v[i].second, v[i].first);
		fprintf(stderr, "\n");
	}
	if (code) sljit_free_code(code, nullptr);
}

bool Rec::build(uint8_t *r, const uint32_t *map, size_t count, Stats *stats)
{
	auto t0 = std::chrono::steady_clock::now();
	std::vector<uint32_t> l = analyse(r, map, count);
	ram = r;
	// (the old code stays in use until the new is made: codemap is what the new code is made against)
	std::vector<uint8_t> old_map = std::move(codemap);
	codemap.assign(SIZE / 2 + 2, 0);
	for (uint32_t o : l) codemap[o >> 1] = 1;
	Gen g(*this, r);
	if (!g.build(l)) {
		codemap = std::move(old_map);
		return false;
	}
	if (code) sljit_free_code(code, nullptr);
	code = g.result;
	entry = reinterpret_cast<void (*)(void *, void *, uintptr_t)>(code);
	label = std::move(g.labels);
	compiled.assign(SIZE / 2, 0);
	bad.assign(SIZE / 2, 0);
	for (uint32_t o : l) compiled[o >> 1] = op_at(r, o);
	list = std::move(l);
	chunk_img.clear();
	chunk_mask.clear();
	if (!list.empty() && list.back() + 8 <= SIZE) {   // (else recheck goes halfword by halfword)
		chunk_lo = list.front() & ~7u;
		const uint32_t n = ((list.back() + 2 - chunk_lo) + 7) / 8;
		chunk_img.assign(n, 0);
		chunk_mask.assign(n, 0);
		memcpy(chunk_img.data(), r + chunk_lo, size_t(n) * 8);
		for (uint32_t o : list) memset(reinterpret_cast<uint8_t *>(chunk_mask.data()) + (o - chunk_lo), 0xff, 2);
	}
	instructions = list.size();
	mismatched = 0;
	off = 0;
	builds++;
	if (stats) {
		stats->instructions = instructions;
		stats->native = g.natives;
		stats->code_bytes = g.code_bytes;
		stats->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	}
	return true;
}

size_t Rec::recheck()
{
	// first 8 bytes at a time, the compiled halfwords only (a mask), against the bytes they were made from
	bool same = true;
	for (size_t i = 0; i < chunk_img.size() && same; i++) {
		uint64_t v;
		memcpy(&v, ram + chunk_lo + i * 8, 8);
		same = ((v ^ chunk_img[i]) & chunk_mask[i]) == 0;
	}
	if (same && mismatched == 0) {
		off = code == nullptr;
		return 0;
	}
	mismatched = 0;
	for (uint32_t o : list) {
		const bool b = op_at(ram, o) != compiled[o >> 1];
		bad[o >> 1] = b;
		mismatched += b;
	}
	off = code == nullptr || mismatched != 0;
	return mismatched;
}

void Rec::code_written(uint32_t o, int size)
{
	if (codemap.empty() || !ram) return;
	o &= SIZE - 1;
	const uint32_t h0 = o >> 1, h1 = ((o + uint32_t(size) - 1) & (SIZE - 1)) >> 1;
	for (uint32_t h = h0;; h = (h + 1) & (SIZE / 2 - 1)) {
		if (codemap[h]) {
			const bool now = op_at(ram, h * 2) != compiled[h];
			if (now != bool(bad[h])) {
				bad[h] = now;
				if (now) mismatched++;
				else mismatched--;
			}
		}
		if (h == h1) break;
	}
	off = code == nullptr || mismatched != 0;
}

void Rec::execute(sh2::cpu &c)
{
	St &s = *c.m_sh2_state;
	do {
		uintptr_t l = 0;
		if (off) steps_off++;
		else if (s.m_delay || c.m_test_irq) steps_delay++;
		else if (!(l = lookup(s.pc))) {
			steps_unmapped++;
			if (s.pc - BASE < SIZE) {
				if (unmapped.size() < 256 && std::find(unmapped.begin(), unmapped.end(), s.pc) == unmapped.end()) unmapped.push_back(s.pc);
				if (report && stats_on) {
					if (unmapped_n.empty()) unmapped_n.assign(SIZE / 2, 0);
					unmapped_n[(s.pc - BASE) >> 1]++;
				}
			} else steps_outside++;
		}
		if (l) {
			entries++;
			entry(&s, &c, l);
		} else
			c.step();
	} while (s.icount > 0);
}

} // namespace sh2rec

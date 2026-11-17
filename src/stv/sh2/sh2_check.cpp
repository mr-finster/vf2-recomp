// Checking the SH-2 recompiler against the interpreter (sh2_rec.h): the test bus, whole-state comparison, the
// made-up vectors, and the start-up self-check. No game data: every vector is made up here.
#include "sh2_rec.h"
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <memory>

namespace sh2rec {

using St = sh2::sh_common_execution::internal_sh2_state;

// ---- the test bus ----

uint32_t test_bus::dev(uint32_t a, int size, bool write, uint32_t v)
{
	// the SH7604's FTCSR read as a byte: as on the chip, a read that changes nothing and a value that holds within
	// a slice (the wait loops count on it: sh2_rec.h, Rec::Spin), so neither counted nor logged here
	if (!write && a == 0xFFFFFE11u && size == 1) return (a * 0x9E3779B1u) >> 24;
	if (!write) {
		uint32_t x = a * 0x9E3779B1u ^ (n * 0x85EBCA6Bu + 0x165667B1u);
		x ^= x >> 15;
		x *= 0x2C1B3C6Du;
		x ^= x >> 12;
		v = size == 4 ? x : size == 2 ? (x & 0xffff) : (x & 0xff);
	}
	n++;
	log.push_back({ a, v, uint8_t(size), uint8_t(write) });
	return v;
}

uint32_t test_bus::rd(uint32_t a, int size)
{
	if (wram(a)) {
		const uint8_t *p = ram + (a & 0xfffff);
		const uint32_t o = a & 0xfffff;
		if (o + uint32_t(size) > 0x100000) return dev(a, size, false, 0);   // (past the end: not RAM here)
		return size == 4 ? uint32_t(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) : size == 2 ? uint32_t(p[0] << 8 | p[1]) : p[0];
	}
	return dev(a, size, false, 0);
}

void test_bus::wr(uint32_t a, uint32_t v, int size)
{
	if (wram(a) && (a & 0xfffff) + uint32_t(size) <= 0x100000) {
		uint8_t *p = ram + (a & 0xfffff);
		if (size == 4) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
		else if (size == 2) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }
		else p[0] = uint8_t(v);
		if (rec) rec->written(a & 0xfffff, size);
		low_write = std::min(low_write, a & 0xfffff);
		return;
	}
	dev(a, size, true, v);
}

// ---- whole state ----

cpu_state cpu_state::of(const sh2::cpu &c)
{
	const St &s = *c.m_sh2_state;
	cpu_state x;
	memcpy(x.r, s.r, sizeof x.r);
	x.pc = s.pc; x.pr = s.pr; x.sr = s.sr; x.gbr = s.gbr; x.vbr = s.vbr; x.mach = s.mach; x.macl = s.macl;
	x.delay = s.m_delay; x.pending_irq = s.pending_irq; x.pending_nmi = s.pending_nmi; x.test_irq = c.m_test_irq;
	x.icount = s.icount; x.internal_irq_level = s.internal_irq_level; x.sleep_mode = s.sleep_mode;
	return x;
}

void cpu_state::put(sh2::cpu &c) const
{
	St &s = *c.m_sh2_state;
	s = St{};
	memcpy(s.r, r, sizeof r);
	s.pc = pc; s.pr = pr; s.sr = sr; s.gbr = gbr; s.vbr = vbr; s.mach = mach; s.macl = macl;
	s.m_delay = delay; s.pending_irq = pending_irq; s.pending_nmi = pending_nmi; c.m_test_irq = test_irq;
	s.icount = icount; s.internal_irq_level = internal_irq_level; s.sleep_mode = sleep_mode;
	c.m_internal_irq_vector = 0x40;
}

bool cpu_state::operator==(const cpu_state &o) const
{
	return !memcmp(r, o.r, sizeof r) && pc == o.pc && pr == o.pr && sr == o.sr && gbr == o.gbr && vbr == o.vbr && mach == o.mach &&
		macl == o.macl && delay == o.delay && pending_irq == o.pending_irq && pending_nmi == o.pending_nmi && test_irq == o.test_irq &&
		icount == o.icount && internal_irq_level == o.internal_irq_level && sleep_mode == o.sleep_mode;
}

std::string cpu_state::diff(const cpu_state &o) const
{
	std::string s;
	char b[96];
	auto f = [&](const char *name, int64_t a, int64_t c) {
		if (a == c) return;
		snprintf(b, sizeof b, "%s%s %llx/%llx", s.empty() ? "" : ", ", name, (long long)a & 0xffffffffll, (long long)c & 0xffffffffll);
		s += b;
	};
	static const char *rn[16] = { "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15" };
	for (int i = 0; i < 16; i++) f(rn[i], r[i], o.r[i]);
	f("PC", pc, o.pc); f("PR", pr, o.pr); f("SR", sr, o.sr); f("GBR", gbr, o.gbr); f("VBR", vbr, o.vbr);
	f("MACH", mach, o.mach); f("MACL", macl, o.macl); f("delay", delay, o.delay); f("pending_irq", pending_irq, o.pending_irq);
	f("pending_nmi", pending_nmi, o.pending_nmi); f("test_irq", test_irq, o.test_irq); f("icount", icount, o.icount);
	f("internal_irq_level", internal_irq_level, o.internal_irq_level); f("sleep_mode", sleep_mode, o.sleep_mode);
	return s;
}

// ---- made-up vectors ----

namespace {

struct rng
{
	uint64_t s;
	uint32_t next()
	{
		s ^= s << 13; s ^= s >> 7; s ^= s << 17;
		return uint32_t(s >> 11);
	}
	uint32_t below(uint32_t n) { return next() % n; }
	bool chance(uint32_t pct) { return below(100) < pct; }
};

constexpr uint32_t SNIP = 32;                  // bytes a snippet
constexpr uint32_t CODE_LO = 0x1000, CODE_HI = 0xF0000;
constexpr uint32_t WIN_LO = 0xFD000, WIN_HI = 0x100000;   // the data window the registers mostly point into
constexpr uint32_t PER_BATCH = (CODE_HI - CODE_LO) / SNIP;

// The delayed branches, each with random fields
uint16_t branch_form(int k, rng &g)
{
	const uint16_t n = uint16_t(g.below(16) << 8);
	switch (k) {
	case 0: return uint16_t(0xA000 | (g.chance(50) ? (g.below(16) - 8) & 0xfff : g.below(0x1000)));   // BRA
	case 1: return uint16_t(0xB000 | (g.chance(50) ? (g.below(16) - 8) & 0xfff : g.below(0x1000)));   // BSR
	case 2: return uint16_t(0x8D00 | g.below(256));   // BT/S
	case 3: return uint16_t(0x8F00 | g.below(256));   // BF/S
	case 4: return uint16_t(0x402B | n);              // JMP @Rn
	case 5: return uint16_t(0x400B | n);              // JSR @Rn
	case 6: return 0x000B;                            // RTS
	case 7: return uint16_t(0x0023 | n);              // BRAF Rn
	case 8: return uint16_t(0x0003 | n);              // BSRF Rn
	default: return 0x002B;                           // RTE
	}
}
constexpr int BRANCH_FORMS = 10;

// A register's value: mostly a pointer into the data window, else device space, a small number, code, or anything
uint32_t reg_value(rng &g)
{
	const uint32_t k = g.below(100);
	if (k < 45) return 0x06000000 + WIN_LO + 0x1000 + (g.below(0x1000) & ~0u);   // (any alignment)
	if (k < 55) return 0x26000000 + WIN_LO + 0x1000 + g.below(0x1000);             // the cache-through view
	if (k < 70) return g.below(64);
	if (k < 80) {
		static const uint32_t dev[] = { 0x05F80000, 0x05FE0000, 0x05C00000, 0x25FE0000, 0xFFFFFE00, 0x00200000, 0x00100000, 0x40000000, 0x60000000, 0x05A00000 };
		return dev[g.below(10)] + g.below(0x100);
	}
	if (k < 88) return 0x06000000 + CODE_LO + g.below(CODE_HI - CODE_LO);   // code (a jump's target, or a store into it)
	return g.next() ^ (g.next() << 16);
}

struct Side
{
	std::unique_ptr<uint8_t[]> ram{ new uint8_t[0x100000] };
	test_bus bus;
	std::unique_ptr<sh2::cpu> c;
	Side() { bus.ram = ram.get(); c = std::make_unique<sh2::cpu>(bus); }
};

} // namespace

vector_counts run_vectors(vec_kind kind, uint32_t first_op, uint32_t ops, uint32_t stride, int per_op, uint64_t seed, bool log_fails, bool thorough)
{
	vector_counts out;
	rng g{ seed * 0x9E3779B97F4A7C15ull + 1 };
	std::unique_ptr<uint8_t[]> pristine(new uint8_t[0x100000]);
	Side I, R;
	Rec rec;
	R.bus.rec = &rec;
	R.c->m_rec = &rec;
	const uint32_t total = kind == vec_kind::opcodes ? ops : ops * BRANCH_FORMS;
	for (uint32_t done = 0; done < total; done += PER_BATCH) {
		const uint32_t count = std::min(PER_BATCH, total - done);
		// the image: the snippets, random words in the data window
		memset(pristine.get(), 0xff, 0x100000);   // (an illegal opcode between the snippets: the walk stops there, a stray jump traps)
		for (uint32_t o = WIN_LO; o < WIN_HI; o++) pristine[o] = uint8_t(g.next());
		std::vector<uint32_t> seeds;
		std::vector<uint16_t> first(count), second(count);
		for (uint32_t k = 0; k < count; k++) {
			const uint32_t idx = done + k;
			const uint32_t o = CODE_LO + k * SNIP;
			uint16_t w[SNIP / 2];
			for (uint32_t i = 0; i < SNIP / 2; i++) {
				uint16_t v;
				do v = uint16_t(g.next()); while (!valid(v) || (g.chance(70) && (v >> 12) >= 8 && (v >> 12) <= 11));
				w[i] = v;
			}
			if (kind == vec_kind::opcodes) w[0] = uint16_t(first_op + idx * stride);
			else {
				w[0] = branch_form(int(idx % BRANCH_FORMS), g);
				w[1] = uint16_t(first_op + idx / BRANCH_FORMS * stride);
			}
			first[k] = w[0];
			second[k] = w[1];
			for (uint32_t i = 0; i < SNIP / 2; i++) { pristine[o + 2 * i] = uint8_t(w[i] >> 8); pristine[o + 2 * i + 1] = uint8_t(w[i]); }
			seeds.push_back(0x06000000 + o);
		}
		memcpy(I.ram.get(), pristine.get(), 0x100000);
		memcpy(R.ram.get(), pristine.get(), 0x100000);
		if (!rec.build(R.ram.get(), seeds.data(), seeds.size())) {
			out.fail += uint64_t(count) * uint64_t(per_op);
			out.first_fails.push_back("no native code could be made");
			return out;
		}
		for (uint32_t k = 0; k < count; k++) {
			for (int v = 0; v < per_op; v++) {
				cpu_state s{};
				for (int i = 0; i < 16; i++) s.r[i] = reg_value(g);
				if (g.chance(80)) s.r[15] = 0x06000000 + WIN_LO + 0x1800 + (g.below(0x400) & ~3u);
				s.pc = 0x06000000 + CODE_LO + k * SNIP;
				s.pr = g.chance(50) ? 0x06000000 + CODE_LO + g.below(count) * SNIP : reg_value(g);
				s.sr = g.next() & SH_FLAGS;
				s.gbr = g.chance(70) ? 0x06000000 + WIN_LO + 0x1000 + g.below(0x800) : reg_value(g);
				s.vbr = g.chance(70) ? 0x06000000 + WIN_LO : reg_value(g);
				s.mach = g.next();
				s.macl = g.next();
				s.internal_irq_level = -1;
				if (g.chance(10)) {   // interrupts waiting (taken by LDC SR, RTE and the like)
					s.pending_irq = g.next() & 0xffff;
					if (g.chance(30)) s.internal_irq_level = int32_t(g.below(16));
					s.pending_nmi = g.chance(10);
				}
				if (g.chance(5)) {   // a slice that starts in a delay slot, or with the interrupt check pending
					s.pc += 2;
					s.delay = 0x06000000 + CODE_LO + g.below(count) * SNIP;
					s.test_irq = g.chance(30);
				}
				if (g.chance(3)) s.sleep_mode = uint8_t(g.below(3));
				const int slices = 1 + int(g.below(3));
				int budget[3];
				for (int i = 0; i < slices; i++) budget[i] = g.chance(30) ? 1 + int(g.below(4)) : 1 + int(g.below(48));
				s.put(*I.c);
				s.put(*R.c);
				I.bus.log.clear(); I.bus.n = 0; I.bus.low_write = ~0u;
				R.bus.log.clear(); R.bus.n = 0;
				const uint64_t entries = rec.entries;
				std::string why;
				for (int i = 0; i < slices && why.empty(); i++) {
					I.c->m_sh2_state->icount = budget[i];
					R.c->m_sh2_state->icount = budget[i];
					I.c->execute_run();
					R.c->execute_run();
					const cpu_state a = cpu_state::of(*I.c), b = cpu_state::of(*R.c);
					if (!(a == b)) why = "slice " + std::to_string(i) + ": " + a.diff(b);
				}
				if (why.empty() && !(I.bus.log == R.bus.log)) {
					size_t j = 0;
					while (j < I.bus.log.size() && j < R.bus.log.size() && I.bus.log[j] == R.bus.log[j]) j++;
					char b[160];
					snprintf(b, sizeof b, "device accesses differ at %zu of %zu/%zu", j, I.bus.log.size(), R.bus.log.size());
					why = b;
				}
				const uint32_t snip_hi = CODE_LO + count * SNIP;
				bool ram_same = thorough ? memcmp(I.ram.get(), R.ram.get(), 0x100000) == 0
										 : memcmp(I.ram.get() + CODE_LO, R.ram.get() + CODE_LO, snip_hi - CODE_LO) == 0 &&
											   memcmp(I.ram.get() + WIN_LO, R.ram.get() + WIN_LO, WIN_HI - WIN_LO) == 0 &&
											   (I.bus.low_write >= WIN_LO || memcmp(I.ram.get(), R.ram.get(), WIN_LO) == 0);
				if (why.empty() && !ram_same) {
					uint32_t j = 0;
					while (I.ram[j] == R.ram[j]) j++;
					char b[96];
					snprintf(b, sizeof b, "WRAM-H differs at %05X (%02X/%02X)", j, I.ram[j], R.ram[j]);
					why = b;
				}
				if (rec.entries != entries) out.native++;
				if (why.empty()) out.pass++;
				else {
					out.fail++;
					if (out.first_fails.size() < 20) {
						char b[128];
						snprintf(b, sizeof b, "op %04X %04X, budgets", first[k], second[k]);
						std::string d = b;
						for (int i = 0; i < slices; i++) d += " " + std::to_string(budget[i]);
						d += ": " + why;
						// where: the same start again, the failing slice cut short, to the shortest that differs; the
						// interpreter's instructions in it
						std::vector<std::pair<uint32_t, uint16_t>> seen;
						auto run_to = [&](int upto, int cut, bool trace) {
							memcpy(I.ram.get(), pristine.get(), 0x100000);
							memcpy(R.ram.get(), pristine.get(), 0x100000);
							rec.recheck();
							s.put(*I.c);
							s.put(*R.c);
							I.bus.log.clear(); I.bus.n = 0;
							R.bus.log.clear(); R.bus.n = 0;
							seen.clear();
							for (int i = 0; i <= upto; i++) {
								const int bud = i == upto ? cut : budget[i];
								I.c->m_sh2_state->icount = bud;
								R.c->m_sh2_state->icount = bud;
								if (trace && i == upto) {
									I.c->trace = [](void *ctx, sh2::cpu &, uint32_t pc, uint16_t op) { static_cast<std::vector<std::pair<uint32_t, uint16_t>> *>(ctx)->push_back({ pc, op }); };
									I.c->trace_ctx = &seen;
								}
								I.c->execute_run();
								I.c->trace = nullptr;
								R.c->execute_run();
							}
							return cpu_state::of(*I.c) == cpu_state::of(*R.c) && I.bus.log == R.bus.log && !memcmp(I.ram.get(), R.ram.get(), 0x100000);
						};
						int bad_slice = slices - 1;
						for (int i = 0; i < slices; i++)
							if (!run_to(i, budget[i], false)) { bad_slice = i; break; }
						for (int cut = 1; cut <= budget[bad_slice]; cut++)
							if (!run_to(bad_slice, cut, true)) {
								d += "; first differs with slice " + std::to_string(bad_slice) + " cut to " + std::to_string(cut) + ": " +
									 cpu_state::of(*I.c).diff(cpu_state::of(*R.c)) + "; the interpreter ran";
								for (auto &[pc, o] : seen) { char t[24]; snprintf(t, sizeof t, " %08X:%04X", pc, o); d += t; }
								break;
							}
						out.first_fails.push_back(d);
						if (log_fails) fprintf(stderr, "FAIL %s\n", d.c_str());
					}
				}
				// back to the image: the window, or all of it when anything else was written
				bool outside = rec.mismatched != 0 || !ram_same;
				if (!outside) outside = I.bus.low_write < WIN_LO;
				if (outside) {
					out.code_hit++;
					memcpy(I.ram.get(), pristine.get(), 0x100000);
					memcpy(R.ram.get(), pristine.get(), 0x100000);
					if (rec.mismatched) rec.recheck();
				} else {
					memcpy(I.ram.get() + WIN_LO, pristine.get() + WIN_LO, WIN_HI - WIN_LO);
					memcpy(R.ram.get() + WIN_LO, pristine.get() + WIN_LO, WIN_HI - WIN_LO);
				}
			}
		}
	}
	return out;
}

bool self_check(std::string &why)
{
	// every 64th opcode, and every 512th in each delayed branch's slot, a vector each: 2,304 vectors
	vector_counts a = run_vectors(vec_kind::opcodes, 0x0007, 0x10000 / 64, 64, 1, 1, false, false);
	vector_counts b = run_vectors(vec_kind::delay_slots, 0x0011, 0x10000 / 512, 512, 1, 2, false, false);
	if (a.fail || b.fail) {
		why = !a.first_fails.empty() ? a.first_fails[0] : b.first_fails[0];
		return false;
	}
	return true;
}

} // namespace sh2rec

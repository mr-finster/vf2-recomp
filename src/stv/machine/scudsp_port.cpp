// See scudsp_port.h.
#include "scudsp_port.h"
#include "emu.h"
#include "scudsp.h"
#include <cstdlib>

namespace stv {
namespace {

// MAME's members are private to its device; these name them without changing its source (an explicit
// instantiation may name a private member, and the friend function hands the member pointer out)
template <typename Tag, auto M> struct rob { friend constexpr auto robbed(Tag) { return M; } };
#define SCUDSP_MEMBER(m) struct t_##m { friend constexpr auto robbed(t_##m); }; template struct rob<t_##m, &scudsp_cpu_device::m>;
SCUDSP_MEMBER(m_pc) SCUDSP_MEMBER(m_flags) SCUDSP_MEMBER(m_ra) SCUDSP_MEMBER(m_ct0) SCUDSP_MEMBER(m_ct1)
SCUDSP_MEMBER(m_ct2) SCUDSP_MEMBER(m_ct3) SCUDSP_MEMBER(m_delay) SCUDSP_MEMBER(m_top) SCUDSP_MEMBER(m_lop)
SCUDSP_MEMBER(m_rx) SCUDSP_MEMBER(m_mul) SCUDSP_MEMBER(m_ry) SCUDSP_MEMBER(m_alu) SCUDSP_MEMBER(m_ph)
SCUDSP_MEMBER(m_pl) SCUDSP_MEMBER(m_ach) SCUDSP_MEMBER(m_acl) SCUDSP_MEMBER(m_ra0) SCUDSP_MEMBER(m_wa0)
SCUDSP_MEMBER(m_dma) SCUDSP_MEMBER(m_icount) SCUDSP_MEMBER(m_update_mul) SCUDSP_MEMBER(op_dma) SCUDSP_MEMBER(op_end)
#undef SCUDSP_MEMBER
#define DSPM(d, m) ((d).*robbed(t_##m{}))

} // namespace
} // namespace stv

#include "scudsp_rec.inc"

namespace stv {
namespace {

struct scudsp_impl : scudsp_cpu_device, scudsp_port
{
	scudsp_impl() : scudsp_cpu_device(machine_config{}, ":scu:scudsp", nullptr, 14318181)
	{
		out_irq_callback().set([this](int state) { if (out_irq) out_irq(state); });
		in_dma_callback().set([this](offs_t offset, u16 mem_mask) -> u16 { return in_dma ? in_dma(offset, mem_mask) : 0; });
		out_dma_callback().set([this](offs_t offset, u16 data, u16 mem_mask) { if (out_dma) out_dma(offset, data, mem_mask); });
	}
	~scudsp_impl() override
	{
		if (rec && report && getenv("STV_REC_STATS")) rec->print();
	}
	emu::exec_device &exec() override { return *this; }
	uint64_t instructions() const override { return instructions_run; }
	void start_device() override { start(); }
	uint32_t program_control_r() override { return scudsp_cpu_device::program_control_r(); }
	void program_control_w(uint32_t data, uint32_t mem_mask) override
	{
		if (data & mem_mask & 0x10000) program_starts++;
		scudsp_cpu_device::program_control_w(0, data, mem_mask);
	}
	void program_w(uint32_t data) override
	{
		if (rec) rec->changed = true;
		scudsp_cpu_device::program_w(data);
	}
	void ram_address_control_w(uint32_t data) override { scudsp_cpu_device::ram_address_control_w(data); }
	uint32_t ram_address_r() override { return scudsp_cpu_device::ram_address_r(); }
	void ram_address_w(uint32_t data) override { scudsp_cpu_device::ram_address_w(data); }

	// the native code when it's on and can run this slice (no trace hook, no DMA left to step); else, or for the
	// rest of a slice it hands back, MAME's loop
	std::unique_ptr<scudsp_rec> rec;
	void execute_run() override
	{
		if (on_run) on_run();
		if (rec && !on_instruction && !DSPM(*this, m_dma).ex) {
			scudsp_cpu_device &d = *this;
			if (rec->run(d, space(AS_PROGRAM).ram, space(AS_DATA).ram)) return;
		}
		scudsp_cpu_device::execute_run();
	}
	bool set_native(bool on) override
	{
		if (!on) { rec.reset(); return true; }
		if (!rec) rec = std::make_unique<scudsp_rec>();
		return true;
	}
	bool native() const override { return rec != nullptr; }

	void get_state(scudsp_state &s) const override
	{
		auto &d = const_cast<scudsp_cpu_device &>(static_cast<const scudsp_cpu_device &>(*this));
		s = scudsp_state{};
		s.pc = DSPM(d, m_pc); s.ra = DSPM(d, m_ra);
		s.ct[0] = DSPM(d, m_ct0); s.ct[1] = DSPM(d, m_ct1); s.ct[2] = DSPM(d, m_ct2); s.ct[3] = DSPM(d, m_ct3);
		s.delay = DSPM(d, m_delay); s.top = DSPM(d, m_top); s.update_mul = DSPM(d, m_update_mul); s.lop = DSPM(d, m_lop);
		s.flags = DSPM(d, m_flags); s.rx = DSPM(d, m_rx).ui; s.ry = DSPM(d, m_ry).ui; s.pl = DSPM(d, m_pl).ui; s.acl = DSPM(d, m_acl).ui;
		s.ra0 = DSPM(d, m_ra0); s.wa0 = DSPM(d, m_wa0); s.ph = DSPM(d, m_ph).ui; s.ach = DSPM(d, m_ach).ui;
		s.mul = DSPM(d, m_mul); s.alu = DSPM(d, m_alu);
		const auto &m = DSPM(d, m_dma);
		s.dma = { m.src, m.dst, m.add, m.size, m.update, m.ex, m.dir, m.count };
		s.icount = DSPM(d, m_icount);
		auto &self = const_cast<scudsp_impl &>(*this);
		memcpy(s.program, self.space(AS_PROGRAM).ram, sizeof s.program);
		memcpy(s.data, self.space(AS_DATA).ram, sizeof s.data);
	}
	void put_state(const scudsp_state &s) override
	{
		scudsp_cpu_device &d = *this;
		DSPM(d, m_pc) = s.pc; DSPM(d, m_ra) = s.ra;
		DSPM(d, m_ct0) = s.ct[0]; DSPM(d, m_ct1) = s.ct[1]; DSPM(d, m_ct2) = s.ct[2]; DSPM(d, m_ct3) = s.ct[3];
		DSPM(d, m_delay) = s.delay; DSPM(d, m_top) = s.top; DSPM(d, m_update_mul) = s.update_mul; DSPM(d, m_lop) = s.lop;
		DSPM(d, m_flags) = s.flags; DSPM(d, m_rx).ui = s.rx; DSPM(d, m_ry).ui = s.ry; DSPM(d, m_pl).ui = s.pl; DSPM(d, m_acl).ui = s.acl;
		DSPM(d, m_ra0) = s.ra0; DSPM(d, m_wa0) = s.wa0; DSPM(d, m_ph).ui = s.ph; DSPM(d, m_ach).ui = s.ach;
		DSPM(d, m_mul) = s.mul; DSPM(d, m_alu) = s.alu;
		auto &m = DSPM(d, m_dma);
		m.src = s.dma.src; m.dst = s.dma.dst; m.add = s.dma.add; m.size = s.dma.size; m.update = s.dma.update;
		m.ex = s.dma.ex; m.dir = s.dma.dir; m.count = s.dma.count;
		DSPM(d, m_icount) = s.icount;
		if (memcmp(space(AS_PROGRAM).ram, s.program, sizeof s.program) && rec) rec->changed = true;
		memcpy(space(AS_PROGRAM).ram, s.program, sizeof s.program);
		memcpy(space(AS_DATA).ram, s.data, sizeof s.data);
	}
};

} // namespace

std::unique_ptr<scudsp_port> make_scudsp() { return std::make_unique<scudsp_impl>(); }

} // namespace stv

#include "scudsp_check.inc"

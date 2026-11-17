// See scudsp_port.h.
#include "scudsp_port.h"
#include "emu.h"
#include "scudsp.h"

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
	emu::exec_device &exec() override { return *this; }
	uint64_t instructions() const override { return instructions_run; }
	void start_device() override { start(); }
	uint32_t program_control_r() override { return scudsp_cpu_device::program_control_r(); }
	void program_control_w(uint32_t data, uint32_t mem_mask) override
	{
		if (data & mem_mask & 0x10000) program_starts++;
		scudsp_cpu_device::program_control_w(0, data, mem_mask);
	}
	void program_w(uint32_t data) override { scudsp_cpu_device::program_w(data); }
	void ram_address_control_w(uint32_t data) override { scudsp_cpu_device::ram_address_control_w(data); }
	uint32_t ram_address_r() override { return scudsp_cpu_device::ram_address_r(); }
	void ram_address_w(uint32_t data) override { scudsp_cpu_device::ram_address_w(data); }
};

} // namespace

std::unique_ptr<scudsp_port> make_scudsp() { return std::make_unique<scudsp_impl>(); }

} // namespace stv

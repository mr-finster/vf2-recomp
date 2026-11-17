// The SCU DSP: MAME 0.289's scudsp_cpu_device (third_party/mame/scudsp, unchanged) on the stand-in framework in
// scudsp_shim/, behind this interface so the SCU and board don't see that framework. The device itself is an
// execute device on our scheduler (exec()).
#pragma once
#include "../emu/sched.h"
#include <cstdint>
#include <functional>
#include <memory>

namespace stv {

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
};

std::unique_ptr<scudsp_port> make_scudsp();

} // namespace stv

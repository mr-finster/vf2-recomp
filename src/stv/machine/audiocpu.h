// The ST-V's sound CPU: MAME 0.289's 68000 core (third_party/mame/m68000, the generated handlers unchanged) as an
// execute device on our scheduler. Its bus is the board's (stv_state::sound_mem: sound RAM and the SCSP, each with a
// one-cycle before_delay, and the default CPU-space map: autovectors with MAME's VPA sync). The 68000's headers stay
// inside audiocpu.cpp, so the board doesn't see the core's framework stand-ins.
#pragma once
#include "../emu/sched.h"
#include <cstdint>
#include <functional>
#include <memory>

namespace stv {

class audiocpu : public emu::exec_device
{
public:
	// the board's side of the bus: plain accesses (16-bit, big-endian, mem_mask as MAME passes it); the wait states
	// are this class's
	struct bus
	{
		virtual ~bus() = default;
		virtual uint16_t read(uint32_t a, uint16_t mem_mask) = 0;
		virtual void write(uint32_t a, uint16_t data, uint16_t mem_mask) = 0;
	};
	enum region { UNMAPPED, SOUND_RAM, SCSP };
	// which part of sound_mem an address is in
	static region region_of(uint32_t a) { a &= 0xffffff; return a < 0x100000 ? SOUND_RAM : a < 0x101000 ? SCSP : UNMAPPED; }

	audiocpu(bus &b);
	~audiocpu() override;
	void device_start();
	void execute_run() override;
	void execute_set_input(int line, int state) override;
	void execute_reset() override;
	uint32_t execute_min_cycles() const override { return 1; }
	std::function<void(int)> reset_instruction;   // reset_cb (the RESET instruction's line)

	// for traces and checks
	uint32_t pc() const;
	uint32_t genpc() const;                       // what MAME's debugger calls PC (STATE_GENPC: m_pc)
	uint16_t sr() const;
	uint32_t reg(int n) const;                    // D0-D7, A0-A6, USP, SSP
	std::function<void(uint32_t)> on_instruction;
	std::function<void()> on_slice_end;          // after each execute_run, for traces
	int inst_state() const;
	int inst_substate() const;

private:
	struct impl;
	std::unique_ptr<impl> m;
};

} // namespace stv

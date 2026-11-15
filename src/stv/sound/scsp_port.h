// The ST-V's SCSP: MAME 0.289's scsp_device (third_party/mame/scsp: MAME's, with one addition, VF2 Recomp's
// per-group volumes, which leave the output MAME's while both gains are 1), compiled against the stand-in
// framework in shim/, behind this small interface so the board doesn't see that framework.
#pragma once
#include "../emu/sched.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace stv {

class scsp_port
{
public:
	scsp_port(emu::scheduler &s, std::vector<uint8_t> &sound_ram, std::function<uint32_t()> rand);
	~scsp_port();
	void device_start();
	void device_reset();
	uint16_t read(uint32_t offset);                                   // word offset, as the maps call it
	void write(uint32_t offset, uint16_t data, uint16_t mem_mask);
	// irq_cb (offset = the 68000 level, 0 for "the last one"), main_irq_cb (the SCU's sound request)
	std::function<void(uint32_t, uint8_t)> irq;
	std::function<void(int)> main_irq;
	std::function<void(int, const float *, const float *)> samples;   // made samples, if wanted
	std::vector<std::string> unsupported;                            // paths taken that aren't ported
	uint64_t samples_made() const;
	void update_stream();                                             // the sound manager's 50 Hz update
	// the host's volumes for groups of voices (0 the music, 1 the effects and voices; docs/sound-split.md): the
	// group of a slot's next voice, set before it is keyed on, and each group's gain (1: MAME's output)
	void set_next_group(int slot, int group);
	void set_group_gain(int group, float gain);
	int slot_group(int slot) const;                                   // the group of the slot's voice now
	int next_group(int slot) const;
	std::function<void(int)> key_on;                                  // each voice started (its slot), if wanted

private:
	struct impl;
	std::unique_ptr<impl> m;
};

} // namespace stv

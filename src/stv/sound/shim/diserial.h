// Stand-in for MAME's diserial.h (device_serial_interface), for the SCSP's MIDI port. On the ST-V nothing is wired
// to it: device_reset's set_data_frame / set_rate only park MAME's two serial timers at "never", which changes no
// timing. Sending a byte (transmit_register_setup) would start MAME's transmit timer; that path isn't ported, so
// it reports itself.
#pragma once
#include "emu.h"

enum parity_t { PARITY_NONE, PARITY_ODD, PARITY_EVEN, PARITY_MARK, PARITY_SPACE };
enum stop_bits_t { STOP_BITS_0, STOP_BITS_1 = 1, STOP_BITS_1_5 = 2, STOP_BITS_2 = 3 };

class device_serial_interface
{
public:
	device_serial_interface(const machine_config &mconfig, device_t &) : m_host(mconfig.host) {}
	virtual ~device_serial_interface() = default;
	void rx_w(int) { if (m_host->unsupported) m_host->unsupported("SCSP MIDI in"); }
protected:
	void set_data_frame(int, int, parity_t, stop_bits_t) {}
	void set_rate(int) {}
	void transmit_register_setup(u8) { if (m_host->unsupported) m_host->unsupported("SCSP MIDI out"); }
	int transmit_register_get_data_bit() { return 1; }
	void receive_register_extract() {}
	u8 get_received_char() { return 0; }
	virtual void tra_callback() {}
	virtual void tra_complete() {}
	virtual void rcv_complete() {}
private:
	scsp_host *m_host;
};

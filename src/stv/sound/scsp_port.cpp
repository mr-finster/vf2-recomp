// See scsp_port.h.
#include "scsp_port.h"
#include "emu.h"
#include "scsp.h"

namespace stv {

struct scsp_port::impl
{
	scsp_host host;
	machine_config mconfig;
	std::unique_ptr<scsp_device> dev;
	uint64_t made = 0;
};

namespace {
// scsp_device with its protected start/reset reachable
struct scsp_dev : scsp_device
{
	using scsp_device::scsp_device;
	void start() { device_start(); }
	void reset() { device_reset(); }
};
}

scsp_port::scsp_port(emu::scheduler &s, std::vector<uint8_t> &sound_ram, std::function<uint32_t()> rand) : m(std::make_unique<impl>())
{
	m->host.sched = &s;
	m->host.ram = &sound_ram;
	m->host.rand = std::move(rand);
	m->host.samples = [this](int n, const float *l, const float *r) { m->made += uint64_t(n); if (samples) samples(n, l, r); };
	m->host.unsupported = [this](const char *what) {
		for (auto &u : unsupported) if (u == what) return;
		unsupported.push_back(what);
	};
	m->mconfig.host = &m->host;
	m->dev = std::make_unique<scsp_dev>(m->mconfig, ":scsp", nullptr, 22579200);
	m->dev->irq_cb().set([this](offs_t offset, u8 data) { if (irq) irq(offset, data); });
	m->dev->main_irq_cb().set([this](int state) { if (main_irq) main_irq(state); });
	m->dev->on_key_on = [this](int slot) { if (key_on) key_on(slot); };
}

scsp_port::~scsp_port() = default;
void scsp_port::device_start() { static_cast<scsp_dev &>(*m->dev).start(); }
void scsp_port::device_reset() { static_cast<scsp_dev &>(*m->dev).reset(); }
uint16_t scsp_port::read(uint32_t offset) { return m->dev->read(offset); }
void scsp_port::write(uint32_t offset, uint16_t data, uint16_t mem_mask) { m->dev->write(offset, data, mem_mask); }
uint64_t scsp_port::samples_made() const { return m->made; }
void scsp_port::update_stream() { m->dev->update_streams(); }
void scsp_port::set_next_group(int slot, int group) { m->dev->set_next_group(slot, group); }
void scsp_port::set_group_gain(int group, float gain) { m->dev->set_group_gain(group, gain); }
int scsp_port::slot_group(int slot) const { return m->dev->slot_group(slot); }
int scsp_port::next_group(int slot) const { return m->dev->next_group(slot); }

} // namespace stv

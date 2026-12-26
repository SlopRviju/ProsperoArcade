// license:BSD-3-Clause
//============================================================
//
//  ps5sound.cpp - PS5 AudioOut sound module
//
//  One 48 kHz stereo AudioOut port is fed by a dedicated
//  thread.  sceAudioOutOutput blocks until the hardware wants
//  the next grain, so the thread is paced by the device and
//  mixes every open MAME stream into each grain.
//
//============================================================

#include "sound_module.h"

#include "modules/osdmodule.h"

#if defined(OSD_PS5)

#include "modules/lib/osdobj_common.h"
#include "osdcore.h"

#include "ps5sys.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>


namespace osd {

namespace {

class sound_ps5 : public osd_module, public sound_module
{
public:
	sound_ps5() : osd_module(OSD_SOUND_PROVIDER, "ps5"), sound_module()
	{
	}

	virtual ~sound_ps5() { }

	virtual int init(osd_interface &osd, const osd_options &options) override;
	virtual void exit() override;

	virtual uint32_t get_generation() override { return 1; }
	virtual audio_info get_information() override;
	virtual uint32_t stream_sink_open(uint32_t node, std::string name, uint32_t rate) override;
	virtual void stream_close(uint32_t id) override;
	virtual void stream_sink_update(uint32_t id, const int16_t *buffer, int samples_this_frame) override;

private:
	static constexpr uint32_t RATE = 48'000;
	static constexpr uint32_t CHANNELS = 2;
	static constexpr uint32_t GRAIN = 256;   // frames per sceAudioOutOutput call

	struct stream_info
	{
		stream_info(uint32_t rate) : buffer(CHANNELS, rate) { }
		abuffer buffer;
	};

	void output_thread();

	int m_port = -1;
	float m_latency = 0.0f;
	uint32_t m_next_id = 1;
	std::map<uint32_t, std::unique_ptr<stream_info> > m_streams;
	std::mutex m_lock;
	std::thread m_thread;
	std::atomic<bool> m_running{ false };
};


//============================================================
//  init / exit
//============================================================

int sound_ps5::init(osd_interface &osd, const osd_options &options)
{
	int const err = sceAudioOutInit();
	if (err && (unsigned(err) != 0x8026000eU)) // already initialised
		osd_printf_verbose("PS5 sound: sceAudioOutInit returned 0x%08x\n", unsigned(err));

	m_port = sceAudioOutOpen(SCE_USER_SERVICE_USER_ID_SYSTEM, SCE_AUDIO_OUT_PORT_TYPE_MAIN, 0, GRAIN, RATE, SCE_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
	if (m_port < 0)
	{
		osd_printf_error("PS5 sound: sceAudioOutOpen failed (0x%08x)\n", unsigned(m_port));
		m_port = -1;
		return -1;
	}

	m_latency = options.audio_latency();
	m_running = true;
	m_thread = std::thread([this] () { output_thread(); });
	return 0;
}


void sound_ps5::exit()
{
	if (m_running)
	{
		m_running = false;
		m_thread.join();
	}
	if (m_port >= 0)
	{
		sceAudioOutClose(m_port);
		m_port = -1;
	}
	m_streams.clear();
}


//============================================================
//  get_information
//============================================================

audio_info sound_ps5::get_information()
{
	audio_info result;
	result.m_generation = 1;
	result.m_default_sink = 1;
	result.m_default_source = 0;
	result.m_nodes.resize(1);

	auto &node = result.m_nodes[0];
	node.m_name = "ps5";
	node.m_display_name = "PS5 audio output";
	node.m_id = 1;
	node.m_rate = audio_rate_range{ RATE, RATE, RATE };
	node.m_sinks = CHANNELS;
	node.m_sources = 0;
	node.m_port_names.emplace_back("FL");
	node.m_port_names.emplace_back("FR");
	node.m_port_positions.emplace_back(channel_position::FL());
	node.m_port_positions.emplace_back(channel_position::FR());
	return result;
}


//============================================================
//  streams
//============================================================

uint32_t sound_ps5::stream_sink_open(uint32_t node, std::string name, uint32_t rate)
{
	auto stream = std::make_unique<stream_info>(rate);
	if (m_latency > 0.0f)
		stream->buffer.set_latency(m_latency);

	std::lock_guard<std::mutex> guard(m_lock);
	uint32_t const id = m_next_id++;
	m_streams.emplace(id, std::move(stream));
	return id;
}


void sound_ps5::stream_close(uint32_t id)
{
	std::lock_guard<std::mutex> guard(m_lock);
	m_streams.erase(id);
}


void sound_ps5::stream_sink_update(uint32_t id, const int16_t *buffer, int samples_this_frame)
{
	if (samples_this_frame <= 0)
		return;

	std::lock_guard<std::mutex> guard(m_lock);
	auto const found = m_streams.find(id);
	if (found != m_streams.end())
		found->second->buffer.push(buffer, samples_this_frame);
}


//============================================================
//  output_thread
//============================================================

void sound_ps5::output_thread()
{
	alignas(64) int16_t grain[GRAIN * CHANNELS];
	alignas(64) int16_t part[GRAIN * CHANNELS];
	std::vector<int32_t> mix(GRAIN * CHANNELS);

	while (m_running)
	{
		{
			std::lock_guard<std::mutex> guard(m_lock);
			if (m_streams.size() == 1)
			{
				m_streams.begin()->second->buffer.get(grain, GRAIN);
			}
			else
			{
				std::fill(mix.begin(), mix.end(), 0);
				for (auto &stream : m_streams)
				{
					stream.second->buffer.get(part, GRAIN);
					for (uint32_t i = 0; i < GRAIN * CHANNELS; i++)
						mix[i] += part[i];
				}
				for (uint32_t i = 0; i < GRAIN * CHANNELS; i++)
					grain[i] = int16_t(std::clamp<int32_t>(mix[i], -32768, 32767));
			}
		}

		// blocks until the device consumes the previous grain
		sceAudioOutOutput(m_port, grain);
	}

	// flush the pending grain
	sceAudioOutOutput(m_port, nullptr);
}

} // anonymous namespace

} // namespace osd

#else // defined(OSD_PS5)

namespace osd { namespace { MODULE_NOT_SUPPORTED(sound_ps5, OSD_SOUND_PROVIDER, "ps5") } }

#endif // defined(OSD_PS5)

MODULE_DEFINITION(SOUND_PS5, osd::sound_ps5)

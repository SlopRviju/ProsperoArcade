// license:BSD-3-Clause
//============================================================
//
//  ps5video.cpp - PS5 VideoOut presentation
//
//  The frame is drawn in bands by a few threads.  Each draws
//  its band into a small buffer that stays in its cache, then
//  swizzles it into the display's tiled layout with streaming
//  stores; the display flips at vertical blank.
//
//============================================================

#include "ps5video.h"
#include "osdps5.h"
#include "ps5pause.h"

#include "emu.h"
#include "drivenum.h"
#include "render.h"
#include "screen.h"
#include "video.h"

#include "modules/monitor/monitor_module.h"
#include "modules/osdwindow.h"
#include "../frontend/mame/ui/menuitem.h"
#include "../frontend/mame/ui/slider.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string_view>


// global video settings shared with the common window code
osd_video_config video_config;


namespace {

bool s_uhd_refused = false;

} // anonymous namespace


//============================================================
//  frames
//============================================================

ps5_pool &ps5_drawing_threads()
{
	// the emulation waits meanwhile, so its core counts too
	static ps5_pool pool(6);
	return pool;
}


ps5_display *ps5_open_display(bool uhd)
{
	ps5_display *const display = ps5_display::open(uhd ? 3840 : 1920, uhd ? 2160 : 1080);
	static bool const refused = uhd && display && (display->height() < 2160);
	s_uhd_refused = refused;            // only the first time counts
	return display;
}


bool ps5_uhd_refused()
{
	return s_uhd_refused;
}


std::vector<front_setting> ps5_video_panel(ps5_video_settings const &settings, bool italian, bool uhd_display)
{
	std::vector<front_setting> panel = settings.panel(italian);
	if (!uhd_display)
	{
		ps5_video_words const &words = ps5_video_words::pick(italian);
		panel[0].notes[1] = ps5_uhd_refused() ? words.refused : words.next_start;
	}
	return panel;
}


void ps5_show_frame(ps5_display &display, bool half, std::function<void (unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker)> const &draw)
{
	// a band fits in the core's own cache
	constexpr unsigned ROWS = 32;
	static std::vector<std::vector<std::uint32_t> > buffers;
	ps5_pool &pool = ps5_drawing_threads();
	unsigned const width = display.width(), height = display.height();
	buffers.resize(pool.workers());

	display.begin();
	pool.run((height + ROWS - 1) / ROWS, [&] (unsigned band, unsigned worker)
			{
				unsigned const top = band * ROWS, rows = std::min(ROWS, height - top);
				std::vector<std::uint32_t> &buffer = buffers[worker];
				buffer.resize(std::size_t(width) * (ROWS + ROWS / 2));
				if (!half)
				{
					draw(top, top + rows, buffer.data(), worker);
				}
				else
				{
					std::uint32_t *const small = &buffer[std::size_t(width) * ROWS];
					draw(top / 2, (top + rows) / 2, small, worker);
					for (unsigned y = 0; y < rows; y += 2)
					{
						std::uint32_t const *const from = small + std::size_t(y / 2) * (width / 2);
						std::uint32_t *const to = &buffer[std::size_t(y) * width];
						for (unsigned x = 0; x < width / 2; x++)
							to[x * 2] = to[x * 2 + 1] = from[x];
						std::copy(to, to + width, to + width);
					}
				}
				display.put(top, rows, buffer.data());
			});
	display.flip();
}


//============================================================
//  ps5_video
//============================================================

ps5_video::ps5_video(running_machine &machine, std::string const &home, bool italian, bool download)
	: m_machine(machine)
	, m_words(ps5_video_words::pick(italian))
	, m_display(nullptr)
	, m_target(nullptr)
	, m_raster(ps5_drawing_threads())
	, m_home(home)
	, m_italian(italian)
	, m_download(download)
	, m_flat_panel(false)
	, m_too_slow(false)
	, m_frames(0)
	, m_time(0)
	, m_reported(false)
{
}


ps5_video::~ps5_video()
{
	if (m_target)
		m_machine.render().target_free(m_target);
}


bool ps5_video::init(ps5_video_settings const &settings)
{
	m_settings = settings;
	m_display = ps5_open_display(settings.uhd);
	if (!m_display)
		return false;

	// the render target MAME draws into; the first one becomes the UI target
	m_target = m_machine.render().target_alloc();
	m_target->set_bounds(m_display->width(), m_display->height(), 1.0f);

	for (screen_device const &screen : screen_device_enumerator(m_machine.root_device()))
		m_flat_panel = m_flat_panel || (screen.screen_type() == SCREEN_TYPE_LCD);
	return true;
}


//============================================================
//  make_room - the game a little smaller, with a bezel around
//============================================================

std::shared_ptr<ps5_bezel::made const> ps5_video::make_room(render_primitive_list &list, unsigned width, unsigned height, ps5_tube tube)
{
	std::vector<ps5_box> screens;
	render_container const *const menus = m_target->ui_container();
	if (!ps5_raster::find_screens(list, menus, screens) || !m_settings.bezel || (&m_machine.system() == &GAME_NAME(___empty)))
		return nullptr;                 // the last is MAME's own list of games

	if (!m_bezel)
	{
		game_driver const &driver = m_machine.system();
		int const parent = driver_list::non_bios_clone(driver);
		ps5_bezel::game about{ driver.name, "", driver.type.fullname(), driver.manufacturer, driver.year, (driver.flags & machine_flags::SWAP_XY) != 0 };
		if (parent >= 0)
			about.parent = driver_list::driver(parent).name;
		m_bezel = std::make_unique<ps5_bezel>(m_home, m_italian, m_download, about);
	}
	auto const result = m_bezel->get(screens, int(width), int(height), tube);
	if (!result)
		return nullptr;

	// MAME makes the list anew for every frame
	ps5_box const &from = result->from, &to = result->to;
	float const across = to.width() / from.width(), down = to.height() / from.height();
	for (render_primitive &prim : list)
	{
		if (prim.container == menus)
			continue;
		prim.bounds.x0 = to.x0 + (prim.bounds.x0 - from.x0) * across;
		prim.bounds.x1 = to.x0 + (prim.bounds.x1 - from.x0) * across;
		prim.bounds.y0 = to.y0 + (prim.bounds.y0 - from.y0) * down;
		prim.bounds.y1 = to.y0 + (prim.bounds.y1 - from.y0) * down;
	}
	return result;
}


void ps5_video::change_settings(ps5_video_settings const &settings)
{
	if (settings == m_settings)
		return;
	if (settings.uhd != m_settings.uhd)
		m_too_slow = false;
	m_settings = settings;
	m_reported = false;
	m_frames = 0;
	m_time = 0;
}


std::vector<front_setting> ps5_video::panel() const
{
	return ps5_video_panel(m_settings, m_italian, m_display->height() > 1080);
}


void ps5_video::update(bool skip_redraw, ps5_pause_menu *menu)
{
	if (skip_redraw || !m_target)
		return;

	// the display stays as it was opened: 1080p on a 4K one is drawn at half
	// the size, and every pixel shown as four
	bool const half = (m_display->height() > 1080) && (!m_settings.uhd || m_too_slow);
	unsigned const width = m_display->width() / (half ? 2 : 1), height = m_display->height() / (half ? 2 : 1);
	m_target->set_bounds(width, height, 1.0f);

	using clock = std::chrono::steady_clock;
	render_primitive_list &primitives = m_target->get_primitives();
	primitives.acquire_lock();
	auto const start = clock::now();
	ps5_tube const tube = m_flat_panel ? ps5_tube::OFF : m_settings.tube;
	std::shared_ptr<ps5_bezel::made const> const bezel = make_room(primitives, width, height, tube);
	m_raster.begin(primitives, width, height, m_settings.filter, tube, bezel ? &bezel->picture : nullptr, m_target->ui_container(),
			menu ? &menu->draw(int(width), int(height)) : nullptr);
	auto drawn = clock::now() - start;

	// waiting for the display is not drawing
	m_display->begin();
	auto const middle = clock::now();
	ps5_show_frame(*m_display, half, [this] (unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker) { m_raster.draw(top, bottom, rows, worker); });
	drawn += clock::now() - middle;
	primitives.release_lock();
	measure(std::chrono::duration<double, std::milli>(drawn).count());
}


//============================================================
//  measure - how long drawing takes, and whether 4K is worth it
//============================================================

void ps5_video::measure(double milliseconds)
{
	constexpr unsigned FRAMES = 120;
	constexpr double MOST = 7.0;        // of the 16.7 there are

	m_time += milliseconds;
	if (++m_frames < FRAMES)
		return;
	double const average = m_time / m_frames;
	m_frames = 0;
	m_time = 0;

	bool const uhd = m_settings.uhd && !m_too_slow && (m_display->height() > 1080);
	if (!m_reported)
	{
		ps5_log("PS5 video: drawing at %s (%s, screen %s, bezel %s) takes %.1f ms a frame on %u threads\n", uhd ? "4K" : "1080p", m_settings.filter_name(), m_settings.tube_name(), m_settings.bezel_name(), average, ps5_drawing_threads().workers());
		m_reported = true;
	}
	if (uhd && (average > MOST) && !m_machine.paused() && (m_machine.video().speed_percent() < 0.97))
	{
		ps5_log("PS5 video: %.1f ms a frame at 4K and the game at %d%%: going on at 1080p\n", average, int(m_machine.video().speed_percent() * 100));
		m_machine.popmessage("%s", m_words.too_slow);
		m_too_slow = true;
	}
}


//============================================================
//  sliders - the settings, in MAME's own menu
//============================================================

std::vector<ui::menu_item> ps5_video::sliders()
{
	if (m_sliders.empty())
	{
		m_sliders.push_back(std::make_unique<slider_state>(std::string("PS5: ") + m_words.resolution, 0, 1, 1, 1,
				[this] (std::string *text, std::int32_t value) -> std::int32_t
				{
					if (value != SLIDER_NOCHANGE)
					{
						m_settings.uhd = value != 0;
						m_too_slow = false;
						m_reported = false;
						m_frames = 0;
						m_time = 0;
					}
					if (text)
					{
						*text = m_words.resolutions[m_settings.uhd];
						if (m_settings.uhd && (m_display->height() <= 1080))
							text->append(" - ").append(s_uhd_refused ? m_words.refused : m_words.next_start);
						else if (m_settings.uhd && m_too_slow)
							text->append(" - ").append(m_words.too_slow);
					}
					return m_settings.uhd;
				}));
		m_sliders.push_back(std::make_unique<slider_state>(std::string("PS5: ") + m_words.filter, 0, 0, int(ps5_filter::COUNT) - 1, 1,
				[this] (std::string *text, std::int32_t value) -> std::int32_t
				{
					if (value != SLIDER_NOCHANGE)
						m_settings.filter = ps5_filter(value);
					if (text)
						*text = m_words.filters[unsigned(m_settings.filter)];
					return std::int32_t(m_settings.filter);
				}));
		m_sliders.push_back(std::make_unique<slider_state>(std::string("PS5: ") + m_words.tube, 0, 0, int(ps5_tube::COUNT) - 1, 1,
				[this] (std::string *text, std::int32_t value) -> std::int32_t
				{
					if (value != SLIDER_NOCHANGE)
					{
						m_settings.tube = ps5_tube(value);
						m_reported = false;
					}
					if (text)
						*text = m_words.tubes[unsigned(m_settings.tube)];
					return std::int32_t(m_settings.tube);
				}));
		m_sliders.push_back(std::make_unique<slider_state>(std::string("PS5: ") + m_words.bezel, 0, 0, 1, 1,
				[this] (std::string *text, std::int32_t value) -> std::int32_t
				{
					if (value != SLIDER_NOCHANGE)
					{
						m_settings.bezel = value != 0;
						m_reported = false;
					}
					if (text)
						*text = m_words.bezels[m_settings.bezel];
					return m_settings.bezel;
				}));
	}

	std::vector<ui::menu_item> items;
	for (auto const &slider : m_sliders)
	{
		ui::menu_item item(ui::menu_item_type::SLIDER, slider.get());
		item.set_text(slider->description);
		items.push_back(std::move(item));
	}
	return items;
}


//============================================================
//  monitor module - the single display
//============================================================

namespace osd {

namespace {

class ps5_monitor_info : public osd_monitor_info
{
public:
	ps5_monitor_info(monitor_module &module, int width, int height) :
		osd_monitor_info(module, 0, "PS5 display", 16.0f / 9.0f)
	{
		m_pos_size = osd_rect(0, 0, width, height);
		m_usuable_pos_size = m_pos_size;
		m_is_primary = true;
	}

	virtual void refresh() override { }
};


class ps5_monitor_module : public monitor_module
{
public:
	ps5_monitor_module() : monitor_module(OSD_MONITOR_PROVIDER, "ps5")
	{
	}

	virtual int init(osd_interface &osd, const osd_options &options) override
	{
		auto const &ps5opts = dynamic_cast<ps5_options const &>(options);
		m_monitor = std::make_shared<ps5_monitor_info>(*this, ps5opts.video().uhd ? 3840 : 1920, ps5opts.video().uhd ? 2160 : 1080);
		list().push_back(m_monitor);
		return 0;
	}

	virtual void exit() override
	{
		list().clear();
		m_monitor.reset();
	}

	virtual std::shared_ptr<osd_monitor_info> monitor_from_handle(std::uint64_t handle) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> monitor_from_rect(const osd_rect &rect) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> monitor_from_window(const osd_window &window) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> pick_monitor(osd_options &options, int index) override { return m_monitor; }

private:
	std::shared_ptr<osd_monitor_info> m_monitor;
};

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(MONITOR_PS5, osd::ps5_monitor_module)

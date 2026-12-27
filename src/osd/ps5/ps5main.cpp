// license:BSD-3-Clause
//============================================================
//
//  ps5main.cpp - PS5 OSD entry point and interface
//
//  ProsperoArcade: MAME runs either as a payload sent to an ELF loader or as
//  an installed title (eboot.bin); both open the display, the
//  pads and the audio port through the system libraries.
//  Its home directory (roms, cfg, nvram, mame.ini...) is the
//  first "mame" folder found on a USB drive, extended storage
//  or the internal /data partition, falling back to the
//  title's own /download0 storage.
//
//============================================================

#include "osdps5.h"
#include "ps5front.h"
#include "ps5pads.h"
#include "ps5sys.h"
#include "ps5text.h"

#include "emu.h"
#include "drivenum.h"
#include "emuopts.h"
#include "main.h"
#include "mameopts.h"
#include "osdfile.h"

#include "../frontend/mame/ui/menuitem.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <vector>


//============================================================
//  home directory and logging
//============================================================

namespace {

// created when no candidate exists, first one that works
char const *const DEFAULT_HOMES[] =
{
	"/data/mame",
	"/download0/mame"
};

std::string g_home;
// real path of the title's sandbox (/mnt/sandbox/<TID>_<slot>) once the
// jailbreak has moved the process root out of it; empty while sandboxed
std::string g_sandbox;
std::FILE *g_logfile = nullptr;
bool g_jit = false;
std::mutex g_log_lock;
bool s_pause_active = false;
std::string g_errors;                   // what MAME complained about, for the frontend


bool is_directory(char const *path)
{
	struct stat st;
	return !sceKernelStat(path, &st) && S_ISDIR(st.st_mode);
}


void select_home_directory()
{
	for (char const *candidate : PS5_HOMES)
	{
		if (is_directory(candidate))
		{
			g_home = candidate;
			return;
		}
	}
	if (is_directory("/download0/mame"))
	{
		g_home = "/download0/mame";
		return;
	}

	// nothing prepared yet: create a home on the internal drive
	for (char const *candidate : DEFAULT_HOMES)
	{
		if (!sceKernelMkdir(candidate, 0777) || is_directory(candidate))
		{
			g_home = candidate;
			return;
		}
	}
	g_home = DEFAULT_HOMES[0];
}


void log_write(char const *text)
{
	std::lock_guard<std::mutex> guard(g_log_lock);

	sceKernelDebugOutText(0, text);
	std::fputs(text, stdout);
	if (g_logfile)
	{
		std::fputs(text, g_logfile);
		std::fflush(g_logfile);
	}
}

std::string home_roms()
{
	return g_home + "/roms";
}


// MAME translation folder for each system language (SCE_SYSTEM_PARAM_LANG_*).
// Empty for English, for scripts the built-in UI font has no glyphs for
// (Japanese, Korean, Chinese) and for translations MAME ships empty (Arabic,
// Thai): those stay English.
char const *const CONSOLE_LANGUAGES[] =
{
	"",                     //  0 Japanese
	"",                     //  1 English (US)
	"French",               //  2
	"Spanish",              //  3
	"German",               //  4
	"Italian",              //  5
	"Dutch",                //  6
	"Portuguese",           //  7 Portuguese (Portugal)
	"Russian",              //  8
	"",                     //  9 Korean
	"",                     // 10 Chinese (traditional)
	"",                     // 11 Chinese (simplified)
	"Finnish",              // 12
	"Swedish",              // 13
	"Danish",               // 14
	"Norwegian",            // 15
	"Polish",               // 16
	"Portuguese_Brazil",    // 17
	"",                     // 18 English (UK)
	"Turkish",              // 19
	"Spanish_Mexico",       // 20 Spanish (Latin America)
	"",                     // 21 Arabic
	"French_Canada",        // 22
	"Czech",                // 23
	"Hungarian",            // 24
	"Greek",                // 25
	"Romanian",             // 26
	"",                     // 27 Thai
	"Vietnamese",           // 28
	"Indonesian",           // 29
	"Ukrainian"             // 30
};

std::string console_language()
{
	int id = -1;
	int const err = sceSystemServiceParamGetInt(SCE_SYSTEM_SERVICE_PARAM_ID_LANG, &id);
	char const *const name = (!err && (id >= 0) && (unsigned(id) < std::size(CONSOLE_LANGUAGES))) ? CONSOLE_LANGUAGES[id] : "";
	ps5_log("ProsperoArcade: console language %d (0x%08x) -> %s\n", id, unsigned(err), *name ? name : "English");
	return name;
}


// a sandbox path (/app0/..., /download0/...) as seen from the current root
std::string sandbox_path(std::string const &path)
{
	if (g_sandbox.empty())
		return path;
	for (char const *prefix : { "/app0", "/download0" })
	{
		std::size_t const length = std::strlen(prefix);
		if (!path.compare(0, length, prefix) && ((path.length() == length) || (path[length] == '/')))
			return g_sandbox + path;
	}
	return path;
}


// A title has no jitshm capability and runs sandboxed.  OnionHEN (and compatible
// etaHEN-protocol daemons) bump a process's ucred when it drops a request file
// in its sandbox: the daemon writes PROT_EXEC-capable caps (caps[15] |= 0x40 is
// the jitshm bit) and sets uid=0, authid=0x4801000000000013, so the libkernel
// JIT syscalls start answering.  OnionHEN watches
// /mnt/sandbox/<TID>_<slot>/download0/etahen_jailbreak via a vnode kevent, so
// it reacts the moment the file is written; the daemon reads the pid out of
// the JSON, applies the bump, then unlinks the file to signal it is done.
//
// The title must be in OnionHEN's allowlist (see app_jailbreak.exact_title_ids
// in its config.ini): if the title id is unknown the daemon never sets up a
// watcher and the request stays forever.
char const *const SLOT_TOKEN = "/download0/.prosperoarcade_pid";


// OnionHEN also moves the process root out of the sandbox, so /app0 and
// /download0 stop resolving.  The sandbox is still mounted at
// /mnt/sandbox/<TID>_<slot> (the slot number changes between launches):
// find ours by the token written into /download0 before the request.
void locate_sandbox(int pid)
{
	if (is_directory("/app0"))
		return;

	char const *const root = "/mnt/sandbox";
	std::string const wanted = std::to_string(pid);
	osd::directory::ptr dir = osd::directory::open(root);
	for (osd::directory::entry const *entry = dir ? dir->read() : nullptr; entry; entry = dir->read())
	{
		if (entry->name[0] == '.')
			continue;
		std::string const slot = std::string(root) + "/" + entry->name;
		std::FILE *const file = std::fopen((slot + SLOT_TOKEN).c_str(), "r");
		if (!file)
			continue;
		char buffer[16] = { 0 };
		std::fgets(buffer, sizeof(buffer), file);
		std::fclose(file);
		if (wanted == buffer)
		{
			g_sandbox = slot;
			g_home = sandbox_path(g_home);
			ps5_log("ProsperoArcade: outside the sandbox now, title paths are under %s\n", slot.c_str());
			return;
		}
	}
	ps5_log("ProsperoArcade: outside the sandbox, but its folder in %s was not found\n", root);
}


bool request_jit()
{
	char const *const path = "/download0/etahen_jailbreak";
	int const pid = getpid();

	if (std::FILE *const file = std::fopen(SLOT_TOKEN, "w"))
	{
		std::fprintf(file, "%d", pid);
		std::fclose(file);
	}

	if (std::FILE *const file = std::fopen(path, "w"))
	{
		std::fprintf(file, "{\"PID\":\"%d\"}", pid);
		std::fclose(file);
	}
	else
	{
		ps5_log("ProsperoArcade: JIT: cannot write the jailbreak request %s\n", path);
		return false;
	}
	ps5_log("ProsperoArcade: JIT: asked the jailbreak daemon to elevate pid %d\n", pid);

	// wait (up to about five seconds) for the daemon to consume the request
	struct stat st;
	for (int tries = 0; tries < 50; tries++)
	{
		sceKernelUsleep(100000);
		if (sceKernelStat(path, &st))
		{
			ps5_log("ProsperoArcade: JIT: the jailbreak daemon answered\n");
			locate_sandbox(pid);
			sceKernelUnlink(sandbox_path(SLOT_TOKEN).c_str());
			return true;
		}
	}
	sceKernelUnlink(SLOT_TOKEN);
	ps5_log("ProsperoArcade: JIT: no jailbreak daemon answered (is OnionHEN running and is %s in app_jailbreak.exact_title_ids?)\n", "PPSA99289");
	sceKernelUnlink(path);
	return false;
}


// Decide whether the native recompilers may run.  A marker file brackets the
// probe: if the probe ever brings the process down, the marker survives into
// the next launch.  On seeing the marker we skip the probe for this run but
// clear it right away, so the following launch retries once more (a persistent
// problem keeps repeating; a transient one self-heals in two boots).  A file
// named "nojit" in the home opts out of JIT permanently.
void probe_jit()
{
	std::string const marker = g_home + "/jit_probe.running";
	std::string const disabled = g_home + "/nojit";
	struct stat st;

	if (!sceKernelStat(disabled.c_str(), &st))
	{
		ps5_log("ProsperoArcade: JIT disabled by %s\n", disabled.c_str());
		return;
	}
	if (!sceKernelStat(marker.c_str(), &st))
	{
		ps5_log("ProsperoArcade: the last JIT probe did not finish; JIT off this run, will retry next launch\n");
		sceKernelUnlink(marker.c_str());
		return;
	}

	if (std::FILE *const file = std::fopen(marker.c_str(), "w"))
		std::fclose(file);

	// Ask the jailbreak daemon first: if the title is in OnionHEN's allowlist
	// the daemon has a vnode watcher ready and answers in a few ms, so this
	// is cheaper than the probe-fail-request-reprobe dance.  If no daemon is
	// around, probe anyway (older HEN builds leave jitshm already set for
	// payloads loaded via the elfldr).
	bool const jailbroken = request_jit();
	std::string report;
	g_jit = ps5_jit_probe(report);
	if (!g_jit && !jailbroken && request_jit())
		g_jit = ps5_jit_probe(report);

	// the jailbreak may have moved the home out from under the old path
	sceKernelUnlink(sandbox_path(marker).c_str());

	if (g_jit)
		ps5_log("ProsperoArcade: JIT available, native recompilers enabled\n");
	else
		ps5_log("ProsperoArcade: JIT unavailable (%s), recompilers use the C back end\n", report.c_str());
}


// every folder MAME looks for ROMs in by default, in order
std::vector<std::string> rom_paths()
{
	std::vector<std::string> paths{ home_roms(), "/data/roms" };
	for (int usb = 0; usb <= 8; usb++)
		paths.push_back(util::string_format("/mnt/usb%d/roms", usb));
	paths.push_back(sandbox_path("/app0/roms"));
	return paths;
}


// record what MAME will see in its default ROM paths; folders that do not
// exist (drives not connected) are left out
void log_rom_paths()
{
	for (std::string const &path : rom_paths())
	{
		osd::directory::ptr dir = osd::directory::open(path);
		if (!dir)
			continue;

		unsigned count = 0;
		for (osd::directory::entry const *entry = dir->read(); entry; entry = dir->read())
		{
			if (entry->type != osd::directory::entry::entry_type::FILE)
				continue;
			if (count++ < 50)
			{
				std::string const line = util::string_format("ProsperoArcade:   %s/%s (%u bytes)\n", path, entry->name, unsigned(entry->size));
				log_write(line.c_str());
			}
		}
		std::string const line = util::string_format("ProsperoArcade: ROM path %s: %u files\n", path, count);
		log_write(line.c_str());
	}
}

} // anonymous namespace


// set by the title runtime (tools/title/title_runtime.c) when MAME is
// linked as eboot.bin rather than as a payload
extern "C" { __attribute__((weak)) int ps5_title_build = 0; }


void ps5_log(const char *format, ...)
{
	char buffer[2048];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	log_write(buffer);
}


void ps5_notify(const char *format, ...)
{
	SceNotificationRequest request;
	std::memset(&request, 0, sizeof(request));

	va_list args;
	va_start(args, format);
	std::vsnprintf(request.message, sizeof(request.message), format, args);
	va_end(args);

	sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}


const std::string &ps5_home_directory()
{
	return g_home;
}


//============================================================
//  OPTIONS
//============================================================

const options_entry ps5_options::s_option_entries[] =
{
	{ nullptr,                                 nullptr,  core_options::option_type::HEADER,  "PS5 VIDEO OPTIONS" },
	{ PS5OPTION_RESOLUTION,                    "4k",     core_options::option_type::STRING,  "4k or 1080p" },
	{ PS5OPTION_FILTER,                        "sharp",  core_options::option_type::STRING,  "how the game's picture is made bigger: sharp, smooth or rounded" },
	{ PS5OPTION_TUBE,                          "off",    core_options::option_type::STRING,  "the arcade monitor it is shown on: off, flat or curved" },
	{ PS5OPTION_BEZEL,                         "0",      core_options::option_type::BOOLEAN, "show the game's bezel around its picture" },

	{ nullptr,                                 nullptr,  core_options::option_type::HEADER,  "PS5 FRONTEND OPTIONS" },
	{ PS5OPTION_FRONTEND,                      "1",      core_options::option_type::BOOLEAN, "start with ProsperoArcade's own game list instead of MAME's" },
	{ PS5OPTION_ARTWORK,                       "1",      core_options::option_type::BOOLEAN, "download missing pictures and descriptions from ArcadeDB" },

	// End of list
	{ nullptr }
};


ps5_options::ps5_options()
	: osd_options()
{
	add_entries(ps5_options::s_option_entries);

	// a pad is the only input device, so ask before quitting and don't
	// rely on a mouse pointer
	set_default_value(OPTION_CONFIRM_QUIT, "1");
	set_default_value(OPTION_UI_MOUSE, "0");

	// native recompilers only when the JIT probe succeeded
	set_default_value(OPTION_DRC_USE_C, g_jit ? "0" : "1");

	// a title cannot chdir, so every relative default path (cfg, nvram,
	// ini, artwork...) is anchored to the home directory instead
	for (auto const &entry : std::vector<entry::shared_ptr>(entries()))
	{
		if (entry->names().empty())
			continue;
		if ((entry->type() != option_type::PATH) && (entry->type() != option_type::MULTIPATH))
			continue;

		std::string const &value = entry->default_value();
		if (value.empty() || (value == OSDOPTVAL_NONE) || (value == OSDOPTVAL_AUTO))
			continue;

		std::string anchored;
		std::string::size_type start = 0;
		while (start <= value.length())
		{
			std::string::size_type end = value.find(';', start);
			if (end == std::string::npos)
				end = value.length();
			std::string const part = value.substr(start, end - start);
			if (!anchored.empty())
				anchored.push_back(';');
			if (part.empty() || (part[0] == '/') || (part[0] == '$'))
				anchored.append(part);
			else if (part == ".")
				anchored.append(g_home);
			else
				anchored.append(g_home).append("/").append(part);
			start = end + 1;
		}
		set_default_value(entry->name(), std::move(anchored));
	}

	// ROMs in the home directory, /data/roms, the USB drives, then the
	// title's own folder (dist/PPSA99289/roms, mounted read-only as /app0/roms)
	std::string media_path;
	for (std::string const &path : rom_paths())
		media_path.append(media_path.empty() ? "" : ";").append(path);
	set_default_value(OPTION_MEDIAPATH, std::move(media_path));

	// MAME speaks the console's language unless mame.ini says otherwise;
	// translations in the home directory, then the title's own
	set_default_value(OPTION_LANGUAGEPATH, g_home + "/language;" + sandbox_path("/app0/language"));
	set_default_value(OPTION_LANGUAGE, console_language());
}


bool ps5_options::italian() const
{
	return !std::strcmp(language(), "Italian");
}


//============================================================
//  ps5_save_video_settings
//============================================================

void ps5_save_video_settings(ps5_video_settings const &settings)
{
	std::string const path = g_home + "/mame.ini";
	std::string text;
	if (std::FILE *const file = std::fopen(path.c_str(), "rb"))
	{
		char buffer[4096];
		while (std::size_t const size = std::fread(buffer, 1, sizeof(buffer), file))
			text.append(buffer, size);
		bool const good = !std::ferror(file);
		std::fclose(file);
		if (!good)
			return;                     // better the old settings than none at all
	}
	else if (errno != ENOENT)
	{
		return;
	}

	std::string const changed = settings.change_ini(text);
	if (changed == text)
		return;
	std::FILE *const file = std::fopen(path.c_str(), "wb");
	bool good = file && (std::fwrite(changed.data(), 1, changed.size(), file) == changed.size());
	if (file && std::fclose(file))
		good = false;
	if (!good)
		ps5_log("ProsperoArcade: cannot write %s\n", path.c_str());
}


//============================================================
//  osd_setup_osd_specific_emu_options
//============================================================

void osd_setup_osd_specific_emu_options(emu_options &opts)
{
	opts.add_entries(osd_options::s_option_entries);
}


//============================================================
//  osd_set_aggressive_input_focus
//============================================================

void osd_set_aggressive_input_focus(bool aggressive_focus)
{
	// the payload always owns the display and the pads
}


//============================================================
//  construction/destruction
//============================================================

ps5_osd_interface::ps5_osd_interface(ps5_options &options, ps5_session &session)
	: osd_common_t(options)
	, m_options(options)
	, m_session(session)
	, m_text(std::make_unique<ps5_text_input>())
{
}


ps5_osd_interface::~ps5_osd_interface()
{
}


//============================================================
//  init
//============================================================

void ps5_osd_interface::init(running_machine &machine)
{
	osd_common_t::init(machine);

	// benchmarking runs without throttling, sound or video
	int const bench = options().bench();
	if (bench > 0)
	{
		options().set_value(OPTION_SLEEP, false, OPTION_PRIORITY_MAXIMUM);
		options().set_value(OPTION_THROTTLE, false, OPTION_PRIORITY_MAXIMUM);
		options().set_value(OSDOPTION_SOUND, "none", OPTION_PRIORITY_MAXIMUM);
		options().set_value(OPTION_SECONDS_TO_RUN, bench, OPTION_PRIORITY_MAXIMUM);
	}

	osd_common_t::init_subsystems();
}


//============================================================
//  osd_exit
//============================================================

void ps5_osd_interface::osd_exit()
{
	osd_common_t::osd_exit();
}


//============================================================
//  video
//============================================================

bool ps5_osd_interface::video_init()
{
	m_video = std::make_unique<ps5_video>(machine(), ps5_home_directory(), options().italian(), options().artwork());
	return m_video->init(options().video());
}


void ps5_osd_interface::video_exit()
{
	m_text->exit();
	close_pause(false);
	m_swallow = s_pause_active = false;
	if (m_video)
		save_video_settings();
	m_video.reset();
	osd_common_t::video_exit();
}


std::vector<ui::menu_item> ps5_osd_interface::get_slider_list()
{
	return m_video ? m_video->sliders() : std::vector<ui::menu_item>();
}


// what was changed in the slider menu, for this game and the next ones
void ps5_osd_interface::save_video_settings()
{
	ps5_video_settings const &settings = m_video->settings();
	if (settings == options().video())
		return;
	options().set_value(PS5OPTION_RESOLUTION, settings.resolution_name(), OPTION_PRIORITY_MAXIMUM);
	options().set_value(PS5OPTION_FILTER, settings.filter_name(), OPTION_PRIORITY_MAXIMUM);
	options().set_value(PS5OPTION_TUBE, settings.tube_name(), OPTION_PRIORITY_MAXIMUM);
	options().set_value(PS5OPTION_BEZEL, settings.bezel_name(), OPTION_PRIORITY_MAXIMUM);
	ps5_save_video_settings(settings);
}


//============================================================
//  update
//============================================================

void ps5_osd_interface::update(bool skip_redraw)
{
	osd_common_t::update(skip_redraw);

	// L2 + R2 over a menu: on-screen keyboard, drawn into this frame's UI
	m_text->update(machine(), m_video ? m_video->target() : nullptr);

	update_pause();

	if (m_video)
	{
		// a paused game skips most of its frames, but the menu has to move
		bool const paused = m_pause.is_open();
		m_video->update(skip_redraw && !paused, paused ? &m_pause : nullptr);
		if (!ps5_menu_active() && !paused)
			save_video_settings();      // the console may close the app at any moment
	}
}


//============================================================
//  pause - OPTIONS + touch pad: the game waits behind a menu
//============================================================

bool ps5_pause_active()
{
	return s_pause_active;
}


void ps5_osd_interface::open_pause()
{
	m_was_paused = machine().paused();
	if (!m_was_paused)
		machine().pause();

	// the picture must be seen as it is, to choose how it should be
	m_brightness = machine().options().pause_brightness();
	machine().options().set_value(OPTION_PAUSE_BRIGHTNESS, 1.0f, OPTION_PRIORITY_MAXIMUM);

	ps5_pause_menu::exit const way_out = m_session.own_list ? ps5_pause_menu::exit::NONE
			: m_session.outside ? ps5_pause_menu::exit::PROSPEROFRONT : ps5_pause_menu::exit::CONSOLE;
	m_pause.open(options().italian(), machine().system().type.fullname(), way_out, m_video->panel());
}


void ps5_osd_interface::close_pause(bool resume)
{
	if (!m_pause.is_open())
		return;
	m_pause.close();
	m_swallow = true;                   // what closed it is not for the game
	machine().options().set_value(OPTION_PAUSE_BRIGHTNESS, m_brightness, OPTION_PRIORITY_MAXIMUM);
	if (resume && !m_was_paused)
		machine().resume();
}


void ps5_osd_interface::update_pause()
{
	ScePadData pad;
	std::memset(&pad, 0, sizeof(pad));
	int const handle = ps5_primary_pad_handle();
	bool const there = (handle >= 0) && !scePadReadState(handle, &pad) && pad.connected;
	if (!there)
		pad.buttons = 0;
	unsigned const held = there ? front_keys(pad) : 0;

	constexpr std::uint32_t COMBO = SCE_PAD_BUTTON_OPTIONS | SCE_PAD_BUTTON_TOUCH_PAD;
	bool const combo = (pad.buttons & COMBO) == COMBO, pressed = combo && !m_combo_down;
	m_combo_down = combo;
	if (m_swallow && !pad.buttons && !held)
		m_swallow = false;

	if (!m_pause.is_open())
	{
		if (pressed && m_video && m_video->target() && !ps5_menu_active() && !ps5_keyboard_active()
				&& (machine().phase() >= machine_phase::RESET) && !machine().exit_pending() && (&machine().system() != &GAME_NAME(___empty)))
			open_pause();
	}
	else if (pressed || ps5_menu_active())
	{
		close_pause(true);
	}
	else
	{
		auto const now = std::chrono::steady_clock::now().time_since_epoch();
		ps5_pause_menu::action const action = m_pause.update(held, std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
		m_video->change_settings(ps5_video_settings::from_panel(m_pause.settings()));
		switch (action)
		{
		case ps5_pause_menu::action::RESUME:
			close_pause(true);
			break;
		case ps5_pause_menu::action::CHANGE_GAME:
		case ps5_pause_menu::action::LEAVE:
			m_session.next = (action == ps5_pause_menu::action::LEAVE) ? ps5_session::wish::QUIT : ps5_session::wish::LIST;
			m_session.rom = machine().system().name;
			ps5_log("ProsperoArcade: pause menu: leaving %s for %s\n", m_session.rom.c_str(), (action == ps5_pause_menu::action::LEAVE) ? "good" : "another game");
			close_pause(false);
			machine().schedule_exit();
			break;
		default:
			break;
		}
	}
	s_pause_active = m_pause.is_open() || m_swallow;
}


//============================================================
//  input
//============================================================

void ps5_osd_interface::input_update(bool relative_reset)
{
	poll_input_modules(relative_reset);
}


void ps5_osd_interface::check_osd_inputs()
{
}


//============================================================
//  output_callback - route osd_printf_* to the logs
//============================================================

void ps5_osd_interface::output_callback(osd_output_channel channel, const util::format_argument_pack<char> &args)
{
	switch (channel)
	{
	case OSD_OUTPUT_CHANNEL_VERBOSE:
		if (!verbose())
			return;
		break;
	case OSD_OUTPUT_CHANNEL_DEBUG:
#ifndef MAME_DEBUG
		return;
#else
		break;
#endif
	default:
		break;
	}

	std::string const text = util::string_format(args);
	log_write(text.c_str());
	if ((channel == OSD_OUTPUT_CHANNEL_ERROR) && (g_errors.size() < 2000))
		g_errors.append(text);
}


//============================================================
//  running MAME
//============================================================

namespace {

// MAME's options and interface are made anew for every start
int run_mame(std::vector<std::string> args, ps5_session &session)
{
	g_errors.clear();
	session.next = ps5_session::wish::NONE;
	session.own_list = args.size() == 1;
	try
	{
		ps5_options options;
		ps5_osd_interface osd(options, session);
		osd.register_options();
		return emulator_info::start_frontend(options, osd, args);
	}
	catch (std::exception const &ex)
	{
		ps5_log("ProsperoArcade: unhandled exception: %s\n", ex.what());
		g_errors.append(ex.what());
		return EMU_ERR_FATALERROR;
	}
}


std::vector<std::string> split_paths(std::string const &paths)
{
	std::vector<std::string> result;
	std::istringstream stream(paths);
	for (std::string path; std::getline(stream, path, ';'); )
		if (!path.empty())
			result.push_back(path);
	return result;
}


// the frontend and the games started from it, until the user quits
int run_frontend(std::string const &program, ps5_session &session)
{
	std::unique_ptr<ps5_frontend> frontend;
	std::string rom = session.rom;      // where the list starts
	for (;;)
	{
		// read again every time: MAME's menu may have changed mame.ini
		ps5_options options;
		std::ostringstream complaints;
		if (options.read_config())
			mame_options::parse_standard_inis(options, complaints);
		if (!options.frontend())
			return run_mame({ program }, session);

		if (!frontend)
			frontend = std::make_unique<ps5_frontend>(g_home, options.italian(), options.artwork());
		switch (frontend->run(split_paths(options.media_path()), options.video(), rom))
		{
		case front_ui::action::LAUNCH:
			{
				ps5_log("ProsperoArcade: frontend: starting %s\n", rom.c_str());
				int const result = run_mame({ program, rom }, session);
				ps5_log("ProsperoArcade: frontend: back from %s (%d)\n", rom.c_str(), result);
				if (result)
					frontend->report_failure(rom, g_errors);
				else if (session.next == ps5_session::wish::QUIT)
					return EMU_ERR_NONE;
			}
			break;
		case front_ui::action::MAME_MENU:
			run_mame({ program }, session);
			break;
		default:
			return EMU_ERR_NONE;
		}
	}
}

} // anonymous namespace


//============================================================
//  main
//============================================================

int main(int argc, char *argv[])
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	std::setvbuf(stderr, nullptr, _IONBF, 0);

	select_home_directory();
	g_logfile = std::fopen((g_home + "/mame.log").c_str(), "w");
	ps5_log("ProsperoArcade (MAME %s) for PS5 (%s), home %s\n", emulator_info::get_build_version(), ps5_title_build ? "title" : "payload", g_home.c_str());

	// the native recompilers need executable memory; without it they run
	// on the C back end.  The jailbreak can move the title paths, so the
	// ROM folders are set up and listed afterwards.
	probe_jit();

	// show where ROMs go, even before the first one is added
	sceKernelMkdir(home_roms().c_str(), 0777);
	log_rom_paths();

	std::vector<std::string> args;
	if (argc > 0)
		args = osd_get_command_line(argc, argv);
	if (args.empty())
		args.emplace_back("mame");

	// a system or options given on the command line go straight to MAME
	int result = EMU_ERR_FATALERROR;
	ps5_session session;
	try
	{
		if (args.size() > 1)
		{
			session.outside = true;
			result = run_mame(args, session);
		}
		if ((args.size() <= 1) || (session.next == ps5_session::wish::LIST))
			result = run_frontend(args[0], session);
	}
	catch (std::exception const &ex)
	{
		ps5_log("ProsperoArcade: the frontend failed: %s\n", ex.what());
		result = run_mame({ args[0] }, session);
	}
	if (result)
		ps5_notify("ProsperoArcade error: %s", g_errors.substr(0, 900).c_str());

	ps5_display::close();
	ps5_log("ProsperoArcade: exit code %d\n", result);

	if (g_logfile)
	{
		std::fclose(g_logfile);
		g_logfile = nullptr;
	}

	// a title hands control back to the shell instead of returning
	if (ps5_title_build)
		sceSystemServiceLoadExec("exit", nullptr);
	return result;
}

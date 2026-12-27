-- license:BSD-3-Clause
---------------------------------------------------------------------------
--
--   ps5.lua
--
--   Rules for building the PS5 OSD (payload SDK, no SDL)
--
--   The PS5 OSD drives VideoOut, AudioOut and the pads directly.
--   bgfx and the other desktop renderers are not built: the
--   modules the common OSD code registers are compiled in their
--   unsupported form, and ps5stubs.cpp covers the bgfx ones.
--
---------------------------------------------------------------------------

dofile("modules.lua")

BASE_TARGETOS = "unix"

function maintargetosdoptions(_target, _subtarget)
	-- system libraries imported through the payload SDK stubs
	links {
		"SceVideoOut",
		"SceAudioOut",
		"ScePad",
		"SceUserService",
		"SceSystemService",
		"SceSysmodule",
		"pthread",
	}

	configuration { }
end


project ("qtdbg_" .. _OPTIONS["osd"])
	uuid (os.uuid("qtdbg_" .. _OPTIONS["osd"]))
	kind (LIBTYPE)

	removeflags {
		"SingleOutputDir",
	}

	dofile("ps5_cfg.lua")
	includedirs {
		MAME_DIR .. "src/emu",
		MAME_DIR .. "src/osd",
		MAME_DIR .. "src/lib",
		MAME_DIR .. "src/lib/util",
		MAME_DIR .. "3rdparty",
	}

	files {
		MAME_DIR .. "src/osd/modules/debugger/debugqt.cpp",
	}


project ("osd_" .. _OPTIONS["osd"])
	uuid (os.uuid("osd_" .. _OPTIONS["osd"]))
	kind (LIBTYPE)

	removeflags {
		"SingleOutputDir",
	}

	dofile("ps5_cfg.lua")

	includedirs {
		MAME_DIR .. "src/emu",
		MAME_DIR .. "src/devices",
		MAME_DIR .. "src/osd",
		MAME_DIR .. "src/lib",
		MAME_DIR .. "src/lib/util",
		MAME_DIR .. "src/osd/modules/file",
		MAME_DIR .. "src/osd/modules/input",
		MAME_DIR .. "src/osd/modules/render",
		MAME_DIR .. "src/osd/modules/sound",
		MAME_DIR .. "src/osd/ps5",
		MAME_DIR .. "src/frontend/mame",
		MAME_DIR .. "3rdparty/mbedtls/include",
		MAME_DIR .. "3rdparty/mbedtls/library",
		MAME_DIR .. "3rdparty",
		ext_includedir("asio"),
		ext_includedir("zlib"),
	}

	files {
		-- PS5 implementation
		MAME_DIR .. "src/osd/ps5/osdps5.h",
		MAME_DIR .. "src/osd/ps5/ps5sys.h",
		MAME_DIR .. "src/osd/ps5/ps5main.cpp",
		MAME_DIR .. "src/osd/ps5/ps5symbol.cpp",
		MAME_DIR .. "src/osd/ps5/ps5log.h",
		MAME_DIR .. "src/osd/ps5/ps5display.cpp",
		MAME_DIR .. "src/osd/ps5/ps5display.h",
		MAME_DIR .. "src/osd/ps5/ps5pool.h",
		MAME_DIR .. "src/osd/ps5/ps5raster.cpp",
		MAME_DIR .. "src/osd/ps5/ps5raster.h",
		MAME_DIR .. "src/osd/ps5/ps5tube.h",
		MAME_DIR .. "src/osd/ps5/ps5bezel.cpp",
		MAME_DIR .. "src/osd/ps5/ps5bezel.h",
		MAME_DIR .. "src/osd/ps5/ps5pause.cpp",
		MAME_DIR .. "src/osd/ps5/ps5pause.h",
		MAME_DIR .. "src/osd/ps5/ps5ini.h",
		MAME_DIR .. "src/osd/ps5/ps5settings.cpp",
		MAME_DIR .. "src/osd/ps5/ps5settings.h",
		MAME_DIR .. "src/osd/ps5/ps5video.cpp",
		MAME_DIR .. "src/osd/ps5/ps5video.h",
		MAME_DIR .. "src/osd/ps5/ps5sound.cpp",
		MAME_DIR .. "src/osd/ps5/ps5input.cpp",
		MAME_DIR .. "src/osd/ps5/ps5text.cpp",
		MAME_DIR .. "src/osd/ps5/ps5text.h",
		MAME_DIR .. "src/osd/ps5/ps5front.cpp",
		MAME_DIR .. "src/osd/ps5/ps5front.h",
		MAME_DIR .. "src/osd/ps5/ps5catalog.cpp",
		MAME_DIR .. "src/osd/ps5/ps5catalog.h",
		MAME_DIR .. "src/osd/ps5/ps5draw.cpp",
		MAME_DIR .. "src/osd/ps5/ps5draw.h",
		MAME_DIR .. "src/osd/ps5/ps5ui.cpp",
		MAME_DIR .. "src/osd/ps5/ps5ui.h",
		MAME_DIR .. "src/osd/ps5/ps5art.cpp",
		MAME_DIR .. "src/osd/ps5/ps5art.h",
		MAME_DIR .. "src/osd/ps5/ps5net.cpp",
		MAME_DIR .. "src/osd/ps5/ps5net.h",
		MAME_DIR .. "src/osd/ps5/ps5pads.h",
		MAME_DIR .. "src/osd/ps5/ps5ca.h",
		MAME_DIR .. "3rdparty/mbedtls/library/*.c",
		MAME_DIR .. "src/osd/ps5/ps5stubs.cpp",

		-- common OSD code
		MAME_DIR .. "src/osd/watchdog.cpp",
		MAME_DIR .. "src/osd/watchdog.h",
		MAME_DIR .. "src/osd/interface/audio.cpp",
		MAME_DIR .. "src/osd/interface/audio.h",
		MAME_DIR .. "src/osd/interface/inputcode.h",
		MAME_DIR .. "src/osd/interface/inputdev.h",
		MAME_DIR .. "src/osd/interface/inputfwd.h",
		MAME_DIR .. "src/osd/interface/inputman.h",
		MAME_DIR .. "src/osd/interface/inputseq.cpp",
		MAME_DIR .. "src/osd/interface/inputseq.h",
		MAME_DIR .. "src/osd/interface/midiport.h",
		MAME_DIR .. "src/osd/interface/nethandler.cpp",
		MAME_DIR .. "src/osd/interface/nethandler.h",
		MAME_DIR .. "src/osd/interface/output.h",
		MAME_DIR .. "src/osd/interface/uievents.h",
		MAME_DIR .. "src/osd/modules/lib/osdobj_common.cpp",
		MAME_DIR .. "src/osd/modules/lib/osdobj_common.h",
		MAME_DIR .. "src/osd/modules/osdwindow.cpp",
		MAME_DIR .. "src/osd/modules/osdwindow.h",

		-- modules registered by the common code (most compile as unsupported)
		MAME_DIR .. "src/osd/modules/debugger/debug_module.h",
		MAME_DIR .. "src/osd/modules/debugger/debuggdbstub.cpp",
		MAME_DIR .. "src/osd/modules/debugger/debugwin.cpp",
		MAME_DIR .. "src/osd/modules/debugger/none.cpp",
		MAME_DIR .. "src/osd/modules/debugger/xmlconfig.cpp",
		MAME_DIR .. "src/osd/modules/debugger/xmlconfig.h",
		MAME_DIR .. "src/osd/modules/diagnostics/diagnostics_module.h",
		MAME_DIR .. "src/osd/modules/diagnostics/none.cpp",
		MAME_DIR .. "src/osd/modules/font/font_dwrite.cpp",
		MAME_DIR .. "src/osd/modules/font/font_module.h",
		MAME_DIR .. "src/osd/modules/font/font_none.cpp",
		MAME_DIR .. "src/osd/modules/font/font_osx.cpp",
		MAME_DIR .. "src/osd/modules/font/font_sdl.cpp",
		MAME_DIR .. "src/osd/modules/font/font_windows.cpp",
		MAME_DIR .. "src/osd/modules/input/assignmenthelper.cpp",
		MAME_DIR .. "src/osd/modules/input/assignmenthelper.h",
		MAME_DIR .. "src/osd/modules/input/input_common.cpp",
		MAME_DIR .. "src/osd/modules/input/input_common.h",
		MAME_DIR .. "src/osd/modules/input/input_dinput.cpp",
		MAME_DIR .. "src/osd/modules/input/input_module.h",
		MAME_DIR .. "src/osd/modules/input/input_none.cpp",
		MAME_DIR .. "src/osd/modules/input/input_rawinput.cpp",
		MAME_DIR .. "src/osd/modules/input/input_win32.cpp",
		MAME_DIR .. "src/osd/modules/input/input_winhybrid.cpp",
		MAME_DIR .. "src/osd/modules/input/input_x11.cpp",
		MAME_DIR .. "src/osd/modules/input/input_xinput.cpp",
		MAME_DIR .. "src/osd/modules/midi/midi_module.h",
		MAME_DIR .. "src/osd/modules/midi/none.cpp",
		MAME_DIR .. "src/osd/modules/monitor/monitor_common.cpp",
		MAME_DIR .. "src/osd/modules/monitor/monitor_common.h",
		MAME_DIR .. "src/osd/modules/monitor/monitor_dxgi.cpp",
		MAME_DIR .. "src/osd/modules/monitor/monitor_mac.cpp",
		MAME_DIR .. "src/osd/modules/monitor/monitor_module.h",
		MAME_DIR .. "src/osd/modules/monitor/monitor_sdl.cpp",
		MAME_DIR .. "src/osd/modules/monitor/monitor_win32.cpp",
		MAME_DIR .. "src/osd/modules/netdev/netdev_common.cpp",
		MAME_DIR .. "src/osd/modules/netdev/netdev_common.h",
		MAME_DIR .. "src/osd/modules/netdev/netdev_module.h",
		MAME_DIR .. "src/osd/modules/netdev/none.cpp",
		MAME_DIR .. "src/osd/modules/netdev/pcap.cpp",
		MAME_DIR .. "src/osd/modules/netdev/taptun.cpp",
		MAME_DIR .. "src/osd/modules/output/console.cpp",
		MAME_DIR .. "src/osd/modules/output/network.cpp",
		MAME_DIR .. "src/osd/modules/output/none.cpp",
		MAME_DIR .. "src/osd/modules/output/output_module.h",
		MAME_DIR .. "src/osd/modules/output/win32_output.cpp",
		MAME_DIR .. "src/osd/modules/render/draw13.cpp",
		MAME_DIR .. "src/osd/modules/render/drawgdi.cpp",
		MAME_DIR .. "src/osd/modules/render/drawnone.cpp",
		MAME_DIR .. "src/osd/modules/render/drawogl.cpp",
		MAME_DIR .. "src/osd/modules/render/drawsdl.cpp",
		MAME_DIR .. "src/osd/modules/render/render_module.h",
		MAME_DIR .. "src/osd/modules/sound/coreaudio_sound.cpp",
		MAME_DIR .. "src/osd/modules/sound/js_sound.cpp",
		MAME_DIR .. "src/osd/modules/sound/none.cpp",
		MAME_DIR .. "src/osd/modules/sound/sdl_sound.cpp",
		MAME_DIR .. "src/osd/modules/sound/sound_module.cpp",
		MAME_DIR .. "src/osd/modules/sound/sound_module.h",
		MAME_DIR .. "src/osd/modules/sound/wasapi_sound.cpp",
		MAME_DIR .. "src/osd/modules/sound/xaudio2_sound.cpp",
	}


project ("ocore_" .. _OPTIONS["osd"])
	uuid (os.uuid("ocore_" .. _OPTIONS["osd"]))
	kind (LIBTYPE)

	removeflags {
		"SingleOutputDir",
	}

	dofile("ps5_cfg.lua")

	includedirs {
		MAME_DIR .. "src/emu",
		MAME_DIR .. "src/osd",
		MAME_DIR .. "src/lib",
		MAME_DIR .. "src/lib/util",
		MAME_DIR .. "src/osd/ps5",
	}

	files {
		MAME_DIR .. "src/osd/osdcore.cpp",
		MAME_DIR .. "src/osd/osdcore.h",
		MAME_DIR .. "src/osd/osdfile.h",
		MAME_DIR .. "src/osd/strconv.cpp",
		MAME_DIR .. "src/osd/strconv.h",
		MAME_DIR .. "src/osd/osdsync.cpp",
		MAME_DIR .. "src/osd/osdsync.h",
		MAME_DIR .. "src/osd/modules/osdmodule.cpp",
		MAME_DIR .. "src/osd/modules/osdmodule.h",
		MAME_DIR .. "src/osd/modules/lib/osdlib.h",
		MAME_DIR .. "src/osd/modules/file/posixfile.cpp",
		MAME_DIR .. "src/osd/modules/file/posixfile.h",
		MAME_DIR .. "src/osd/modules/file/posixsocket.cpp",
		MAME_DIR .. "src/osd/ps5/ps5dir.cpp",
		MAME_DIR .. "src/osd/ps5/ps5lib.cpp",
	}

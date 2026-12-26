// license:BSD-3-Clause
//============================================================
//
//  ps5catalog.cpp - which hardware a game runs on, in words
//
//============================================================

#include "ps5catalog.h"

#include <algorithm>
#include <cctype>
#include <iterator>


namespace {

// source files are matched from the start of their name; a '*' at the end
// takes everything that begins like that.  The first match counts.
struct system_name
{
	std::string_view source;
	char const *name;
};

constexpr system_name SYSTEMS[] = {
		// arcade boards
		{ "atari/asteroid",             "Atari Asteroids" },
		{ "atari/atarig1",              "Atari G1" },
		{ "atari/atarig42",             "Atari G42" },
		{ "atari/atarigt",              "Atari GT" },
		{ "atari/atarigx2",             "Atari GX2" },
		{ "atari/atarisy1",             "Atari System 1" },
		{ "atari/atarisy2",             "Atari System 2" },
		{ "atari/atarittl",             "Atari TTL" },
		{ "atari/harddriv",             "Atari Hard Drivin'" },
		{ "atlus/cave",                 "Cave 68000" },
		{ "cave/cv1k",                  "Cave CV1000" },
		{ "bally/astrocde",             "Bally Astrocade (arcade)" },
		{ "bally/balsente",             "Bally/Sente SAC-1" },
		{ "bally/mcr*",                 "Bally Midway MCR" },
		{ "capcom/cps1*",               "Capcom CPS-1" },
		{ "capcom/fcrash",              "Capcom CPS-1" },
		{ "capcom/cps2",                "Capcom CPS-2" },
		{ "capcom/cps3",                "Capcom CPS-3" },
		{ "cinematronics/cinemat",      "Cinematronics Vector" },
		{ "cinematronics/leland",       "Cinematronics Leland" },
		{ "cinematronics/dlair*",       "Cinematronics LaserDisc" },
		{ "dataeast/dec0",              "Data East DEC0" },
		{ "dataeast/dec8",              "Data East DEC8" },
		{ "dataeast/deco_mlc",          "Data East MLC" },
		{ "dataeast/decocass",          "Data East Cassette System" },
		{ "exidy/exidy440",             "Exidy 440" },
		{ "gaelco/gaelco2",             "Gaelco 2" },
		{ "gaelco/gaelco3d",            "Gaelco 3D" },
		{ "galaxian/galaxian*",         "Namco Galaxian" },
		{ "galaxian/galaxold",          "Namco Galaxian" },
		{ "galaxian/scramble",          "Konami Scramble" },
		{ "galaxian/scobra",            "Konami Super Cobra" },
		{ "igs/pgm",                    "IGS PGM" },
		{ "igs/pgm2",                   "IGS PGM 2" },
		{ "igs/pgm3",                   "IGS PGM 3" },
		{ "igs/igs_m027*",              "IGS M027" },
		{ "irem/m10",                   "Irem M-10" },
		{ "irem/m14",                   "Irem M-14" },
		{ "irem/m52",                   "Irem M-52" },
		{ "irem/m57",                   "Irem M-57" },
		{ "irem/m58",                   "Irem M-58" },
		{ "irem/m62*",                  "Irem M-62" },
		{ "irem/m63",                   "Irem M-63" },
		{ "irem/m72",                   "Irem M-72" },
		{ "irem/m78",                   "Irem M-78" },
		{ "irem/m80",                   "Irem M-80" },
		{ "irem/m90",                   "Irem M-90" },
		{ "irem/m92",                   "Irem M-92" },
		{ "irem/m102",                  "Irem M-102" },
		{ "irem/m107",                  "Irem M-107" },
		{ "itech/itech32",              "Incredible Technologies 32-bit" },
		{ "itech/itech8",               "Incredible Technologies 8-bit" },
		{ "itech/iteagle",              "Incredible Technologies Eagle" },
		{ "jaleco/megasys1",            "Jaleco Mega System 1" },
		{ "jaleco/ms32",                "Jaleco Mega System 32" },
		{ "kaneko/kaneko16",            "Kaneko 16-bit" },
		{ "kaneko/suprnova",            "Kaneko Super Nova System" },
		{ "konami/djmain",              "Konami DJ Main (beatmania)" },
		{ "konami/firebeat",            "Konami FireBeat" },
		{ "konami/gticlub",             "Konami GTI Club" },
		{ "konami/hornet",              "Konami Hornet" },
		{ "konami/konamigq",            "Konami GQ" },
		{ "konami/konamigs",            "Konami GS" },
		{ "konami/konamigv",            "Konami GV" },
		{ "konami/konamigx",            "Konami System GX" },
		{ "konami/konamim2",            "Konami M2" },
		{ "konami/kpython",             "Konami Python" },
		{ "konami/kpython2",            "Konami Python 2" },
		{ "konami/ksys573",             "Konami System 573" },
		{ "konami/mystwarr",            "Konami Pre-GX" },
		{ "konami/nemesis",             "Konami GX400 / Bubble System" },
		{ "konami/nwk-tr",              "Konami NWK-TR" },
		{ "konami/thunderx",            "Konami Thunder Cross" },
		{ "konami/tmnt*",               "Konami TMNT" },
		{ "konami/twin16",              "Konami Twin16" },
		{ "konami/twinkle",             "Konami Twinkle (beatmania IIDX)" },
		{ "konami/viper",               "Konami Viper" },
		{ "konami/zr107",               "Konami ZR107" },
		{ "midw8080/*",                 "Midway 8080" },
		{ "namco/20pacgal",             "Namco Ms. Pac-Man / Galaga reunion" },
		{ "namco/galaga",               "Namco Galaga" },
		{ "namco/namcoeva",             "Namco EVA" },
		{ "namco/namcofl",              "Namco FL" },
		{ "namco/namcona1",             "Namco NA-1 / NA-2" },
		{ "namco/namconb1",             "Namco NB-1 / NB-2" },
		{ "namco/namcond1",             "Namco ND-1" },
		{ "namco/namcops2",             "Namco System 246 / 256" },
		{ "namco/namcos10",             "Namco System 10" },
		{ "namco/namcos11",             "Namco System 11" },
		{ "namco/namcos12",             "Namco System 12" },
		{ "namco/namcos14x",            "Namco System 147 / 148" },
		{ "namco/namcos1*",             "Namco System 1" },
		{ "namco/namcos21*",            "Namco System 21" },
		{ "namco/namcos22",             "Namco System 22" },
		{ "namco/namcos23",             "Namco System 23" },
		{ "namco/namcos2",              "Namco System 2" },
		{ "namco/namcos86",             "Namco System 86" },
		{ "namco/pacland",              "Namco Pac-Land" },
		{ "nintendo/aleck64",           "Seta Aleck64" },
		{ "nintendo/dkong",             "Nintendo Donkey Kong" },
		{ "nintendo/n8080",             "Nintendo 8080" },
		{ "nintendo/nss",               "Nintendo Super System" },
		{ "nintendo/playch10",          "Nintendo PlayChoice-10" },
		{ "nintendo/punchout",          "Nintendo Punch-Out!!" },
		{ "nintendo/vsnes",             "Nintendo Vs. System" },
		{ "nintendo/snesb*",            "Super Nintendo (arcade bootleg)" },
		{ "nmk/nmk16",                  "NMK 16-bit" },
		{ "pacman/pacman",              "Namco Pac-Man" },
		{ "phoenix/phoenix",            "Amstar Phoenix" },
		{ "psikyo/psikyo",              "Psikyo 68EC020" },
		{ "psikyo/psikyo4",             "Psikyo PS4" },
		{ "psikyo/psikyosh",            "Psikyo SH-2" },
		{ "sega/chihiro",               "Sega Chihiro" },
		{ "sega/dc_atomiswave",         "Sammy Atomiswave" },
		{ "sega/hikaru",                "Sega Hikaru" },
		{ "sega/lindbergh",             "Sega Lindbergh" },
		{ "sega/megaplay",              "Sega Mega Play" },
		{ "sega/megatech",              "Sega Mega-Tech" },
		{ "sega/megadriv_acbl",         "Mega Drive (arcade bootleg)" },
		{ "sega/model1",                "Sega Model 1" },
		{ "sega/model2",                "Sega Model 2" },
		{ "sega/model3",                "Sega Model 3" },
		{ "sega/naomi",                 "Sega NAOMI" },
		{ "sega/segac2",                "Sega System C-2" },
		{ "sega/segae",                 "Sega System E" },
		{ "sega/segag80r",              "Sega G-80 Raster" },
		{ "sega/segag80v",              "Sega G-80 Vector" },
		{ "sega/segahang",              "Sega Hang-On" },
		{ "sega/segaorun",              "Sega OutRun" },
		{ "sega/segas16a",              "Sega System 16A" },
		{ "sega/segas16b*",             "Sega System 16B" },
		{ "sega/system16",              "Sega System 16 (bootleg)" },
		{ "sega/segas18*",              "Sega System 18" },
		{ "sega/segas24",               "Sega System 24" },
		{ "sega/segas32",               "Sega System 32" },
		{ "sega/segasp",                "Sega System SP" },
		{ "sega/segaxbd",               "Sega X Board" },
		{ "sega/segaybd",               "Sega Y Board" },
		{ "sega/stv",                   "Sega ST-V (Titan)" },
		{ "sega/system1",               "Sega System 1 / 2" },
		{ "sega/triforce",              "Triforce" },
		{ "sega/vicdual",               "Sega/Gremlin VIC Dual" },
		{ "sega/zaxxon",                "Sega Zaxxon" },
		{ "seibu/raiden2",              "Seibu Raiden II" },
		{ "seibu/seibuspi",             "Seibu SPI" },
		{ "seta/seta",                  "Seta 1" },
		{ "seta/seta2",                 "Seta 2" },
		{ "seta/ssv",                   "Sammy/Seta/Visco SSV" },
		{ "snk/hng64",                  "SNK Hyper Neo Geo 64" },
		{ "snk/neogeo",                 "SNK Neo Geo MVS" },
		{ "snk/neopcb",                 "SNK Neo Geo MVS" },
		{ "snk/neoprint",               "SNK Neo Print" },
		{ "snk/snk6502",                "SNK 6502" },
		{ "snk/snk68",                  "SNK 68000" },
		{ "snk/snk",                    "SNK Triple Z80" },
		{ "sony/zn",                    "Sony ZN-1 / ZN-2" },
		{ "sony/taitogn",               "Taito G-NET" },
		{ "taito/asuka",                "Taito Asuka & Asuka" },
		{ "taito/qix",                  "Taito Qix" },
		{ "taito/taito_b",              "Taito B System" },
		{ "taito/taito_f2",             "Taito F2 System" },
		{ "taito/taito_f3",             "Taito F3 System" },
		{ "taito/taito_h",              "Taito H System" },
		{ "taito/taito_l",              "Taito L System" },
		{ "taito/taito_o",              "Taito O System" },
		{ "taito/taito_x",              "Taito X System" },
		{ "taito/taito_z",              "Taito Z System" },
		{ "taito/taitoair",             "Taito Air System" },
		{ "taito/taitojc",              "Taito JC System" },
		{ "taito/taitopjc",             "Taito Power-JC" },
		{ "taito/taitosj",              "Taito SJ System" },
		{ "taito/taitottl",             "Taito TTL" },
		{ "taito/taitotx",              "Taito Type X" },
		{ "taito/taitotz",              "Taito Type Zero" },
		{ "taito/taitowlf",             "Taito Wolf System" },
		{ "tecmo/tecmosys",             "Tecmo System" },
		{ "toaplan/toaplan1",           "Toaplan 1" },
		{ "toaplan/raizing*",           "Raizing/8ing" },
		{ "williams/midtunit",          "Midway T-Unit" },
		{ "williams/midvunit",          "Midway V-Unit" },
		{ "williams/midwunit",          "Midway Wolf Unit" },
		{ "williams/midxunit",          "Midway X-Unit" },
		{ "williams/midyunit",          "Midway Y-Unit / Z-Unit" },
		{ "williams/midzeus",           "Midway Zeus" },
		{ "williams/seattle",           "Midway Seattle" },
		{ "williams/vegas",             "Midway Vegas" },
		{ "williams/williams",          "Williams 6809" },
		{ "amiga/alg",                  "American Laser Games" },
		{ "amiga/arsystems",            "Arcadia Multi Select" },
		{ "amiga/cubo",                 "Cubo CD32" },

		// consoles and handhelds
		{ "atari/a2600",                "Atari 2600" },
		{ "atari/a7800",                "Atari 7800" },
		{ "atari/jaguar",               "Atari Jaguar" },
		{ "atari/lynx",                 "Atari Lynx" },
		{ "arcadia/arcadia",            "Emerson Arcadia 2001" },
		{ "bally/astrohome",            "Bally Astrocade" },
		{ "coleco/coleco",              "ColecoVision" },
		{ "coleco/adam",                "Coleco Adam" },
		{ "mattel/intv",                "Intellivision" },
		{ "misc/3do",                   "3DO" },
		{ "nintendo/gamecube",          "Nintendo GameCube" },
		{ "nintendo/gb",                "Game Boy" },
		{ "nintendo/gba",               "Game Boy Advance" },
		{ "nintendo/n64*",              "Nintendo 64" },
		{ "nintendo/nds",               "Nintendo DS" },
		{ "nintendo/nes",               "NES / Famicom" },
		{ "nintendo/pokemini",          "Pokemon Mini" },
		{ "nintendo/snes",              "Super Nintendo" },
		{ "nintendo/vboy",              "Virtual Boy" },
		{ "nintendo/nes_vt*",           "VT (NES clone)" },
		{ "nintendo/vt1682",            "VT1682" },
		{ "nintendo/nes_sh6578",        "SH6578 (NES clone)" },
		{ "pce/uapce",                  "PC Engine (arcade)" },
		{ "nec/pce",                    "PC Engine / TurboGrafx-16" },
		{ "nec/pcfx",                   "PC-FX" },
		{ "philips/cdi",                "Philips CD-i" },
		{ "sega/dccons",                "Dreamcast" },
		{ "sega/mdconsole",             "Mega Drive / Genesis" },
		{ "sega/megadriv_*",            "Mega Drive (plug & play)" },
		{ "sega/saturn",                "Sega Saturn" },
		{ "sega/segapico",              "Sega Pico" },
		{ "sega/sg1000*",               "Sega SG-1000" },
		{ "sega/sms*",                  "Master System / Game Gear" },
		{ "snk/neogeocd",               "Neo Geo CD" },
		{ "snk/ngp",                    "Neo Geo Pocket" },
		{ "sony/psx",                   "PlayStation" },
		{ "sony/ps2sony",               "PlayStation 2" },
		{ "bandai/wswan",               "WonderSwan" },
		{ "handheld/hh_sm5*",           "LCD (Sharp SM5xx)" },
		{ "handheld/hh_tms1k",          "Handheld (TMS1000)" },
		{ "handheld/hh_*",              "Handheld" },
		{ "tvgames/xavix*",             "TV game (XaviX)" },
		{ "tvgames/spg2xx*",            "TV game (SunPlus)" },
		{ "tvgames/generalplus*",       "TV game (GeneralPlus)" },

		// computers
		{ "acorn/bbc*",                 "BBC Micro / Master" },
		{ "acorn/aa310",                "Acorn Archimedes" },
		{ "acorn/electron",             "Acorn Electron" },
		{ "amiga/amiga",                "Commodore Amiga" },
		{ "amstrad/amstrad",            "Amstrad CPC" },
		{ "apple/apple2gs",             "Apple IIGS" },
		{ "apple/apple2*",              "Apple II" },
		{ "apple/mac*",                 "Apple Macintosh" },
		{ "atari/atari400",             "Atari 8-bit" },
		{ "atari/atarist",              "Atari ST" },
		{ "commodore/c64*",             "Commodore 64" },
		{ "commodore/c128",             "Commodore 128" },
		{ "commodore/pet",              "Commodore PET" },
		{ "commodore/plus4",            "Commodore 16 / Plus/4" },
		{ "commodore/vic20",            "Commodore VIC-20" },
		{ "fujitsu/fmtowns",            "FM Towns" },
		{ "msx/msx1*",                  "MSX" },
		{ "msx/msx2*",                  "MSX2" },
		{ "msx/msxtr",                  "MSX turboR" },
		{ "nec/pc8801*",                "NEC PC-88" },
		{ "nec/pc9801*",                "NEC PC-98" },
		{ "pc/at",                      "PC AT" },
		{ "pc/pc",                      "PC XT" },
		{ "sharp/x1",                   "Sharp X1" },
		{ "sharp/x68k",                 "Sharp X68000" },
		{ "sinclair/spec*",             "ZX Spectrum" },
		{ "sinclair/zx",                "ZX80 / ZX81" },
		{ "sinclair/ql",                "Sinclair QL" },

		// pinball and slot machines
		{ "pinball/by*",                "Bally (pinball)" },
		{ "pinball/de_*",               "Data East (pinball)" },
		{ "pinball/gts*",               "Gottlieb System (pinball)" },
		{ "pinball/s11*",               "Williams System 11 (pinball)" },
		{ "pinball/sam",                "Stern S.A.M. (pinball)" },
		{ "pinball/whitestar",          "Sega/Stern Whitestar (pinball)" },
		{ "pinball/wpc_*",              "Williams WPC (pinball)" },
		{ "acorn/aristmk5",             "Aristocrat MK5" },
		{ "aristocrat/aristmk4",        "Aristocrat MK4" },
		{ "aristocrat/aristmk6",        "Aristocrat MK6" },
		{ "barcrest/mpu3",              "Barcrest MPU3" },
		{ "barcrest/mpu4*",             "Barcrest MPU4" },
		{ "barcrest/mpu5*",             "Barcrest MPU5" },
		{ "bfm/bfm_sc1",                "Bell-Fruit Scorpion 1" },
		{ "bfm/bfm_sc2",                "Bell-Fruit Scorpion 2" },
		{ "bfm/bfm_sc4*",               "Bell-Fruit Scorpion 4" },
		{ "bfm/bfm_sc5*",               "Bell-Fruit Scorpion 5" },
		{ "igs/goldstar",               "Golden Star / Cherry Master" },
		{ "igt/peplus",                 "IGT Player's Edge Plus" },
		{ "jpm/jpmimpct*",              "JPM Impact" },
		{ "jpm/jpmsys5*",               "JPM System 5" },
		{ "maygay/maygay1b*",           "Maygay M1 A/B" },
		{ "maygay/maygayep",            "Maygay EPOCH" } };

// folders whose name is not simply a capital letter away
constexpr system_name FOLDERS[] = {
		{ "adp", "ADP" }, { "alliedleisure", "Allied Leisure" }, { "appliedconcepts", "Applied Concepts" },
		{ "att", "AT&T" }, { "bfm", "Bell-Fruit" }, { "bmc", "BMC" }, { "ces", "CES" }, { "cce", "CCE" }, { "dataeast", "Data East" },
		{ "dec", "DEC" }, { "dg", "Data General" }, { "edevices", "Electronic Devices" }, { "handheld", "Handheld" },
		{ "heathzenith", "Heath/Zenith" }, { "hegenerglaser", "Hegener + Glaser" }, { "hp", "HP" }, { "ibm", "IBM" },
		{ "ice", "ICE" }, { "igs", "IGS" }, { "igt", "IGT" }, { "itech", "Incredible Technologies" }, { "jpm", "JPM" },
		{ "midw8080", "Midway 8080" }, { "msx", "MSX" }, { "nec", "NEC" }, { "nmk", "NMK" }, { "olympiaint", "Olympia" },
		{ "pacman", "Pac-Man" }, { "pc", "PC" }, { "pce", "PC Engine" }, { "rca", "RCA" }, { "sgi", "SGI" }, 
		{ "snk", "SNK" }, { "sunelectronics", "Sun Electronics" }, { "svi", "SVI" }, { "tab", "TAB Austria" }, { "ti", "Texas Instruments" }, { "tvgames", "TV game" },
		{ "umc", "UMC" }, { "upl", "UPL" }, { "ussr", "USSR" }, { "vsystem", "Video System" }, { "vtech", "VTech" } };

// folders and files made of nothing, or nearly, but gambling machines
constexpr std::string_view SLOTS[] = {
		"acorn/aristmk5*", "adp/*", "amcoe/*", "aristocrat/*", "astrocorp/*", "barcrest/*", "bfm/*", "bordun/*", "funworld/*",
		"igs/goldstar*", "igs/igs_m036*", "igs/igspoker*", "igs/jackie*", "igs/spoker*", "igs/cabaret*",
		"igt/*", "jpm/*", "konami/konendev*", "konami/kpontoon*", "maygay/*",
		"misc/4enlinea*", "misc/4enraya*", "misc/acefruit*", "misc/aces1*", "misc/acesp*", "misc/amaticmg*", "misc/ampoker2*",
		"misc/amstarz80*", "misc/amuzy*", "misc/astrafr*", "misc/atronic*", "misc/avt*", "misc/bingor*", "misc/blitz68k*",
		"misc/calomega*", "misc/cb2001*", "misc/chsuper*", "misc/coinmstr*", "misc/coinmvga*", "misc/corona*", "misc/dwarfd*",
		"misc/ecoinf*", "misc/extrema*", "misc/gambl186*", "misc/gamtor*", "misc/gei*", "misc/globalfr*", "misc/goldnpkr*",
		"misc/highvdeo*", "misc/interflip8035*", "misc/itgambl*", "misc/jungleyo*", "misc/ltcasino*", "misc/luckybal*",
		"misc/magic10*", "misc/magicard*", "misc/majorpkr*", "misc/mpu12wbk*", "misc/multfish*", "misc/norautp*",
		"misc/piggypas*", "misc/proconn*", "misc/umipoker*", "misc/vpoker*", "misc/wildpkr*", "misc/wms*",
		"subsino/*", "gaelco/sralslot*", "gaelco/goldart*", "nmk/nmkmedal*" };

constexpr std::string_view PINBALL[] = { "pinball/*", "williams/pinball2k*" };

constexpr std::string_view HANDHELD[] = {
		"handheld/*", "tvgames/*", "tiger/*", "nintendo/nes_vt*", "nintendo/vt1682*", "nintendo/nes_sh6578*",
		"sega/megadriv_firecore*", "sega/megadriv_rad*", "sega/megadriv_ybox*", "sega/megadriv_unksoc*", "sega/megadriv_sunmix*" };


// "../../src/mame/capcom/cps2.cpp" to "capcom/cps2"
std::string_view short_source(std::string_view source)
{
	std::string_view::size_type const root = source.rfind("src/mame/");
	if (root != std::string_view::npos)
		source.remove_prefix(root + 9);
	std::string_view::size_type const dot = source.rfind('.');
	return source.substr(0, dot);
}

bool matches(std::string_view source, std::string_view pattern)
{
	if (!pattern.empty() && (pattern.back() == '*'))
		return source.starts_with(pattern.substr(0, pattern.size() - 1));
	return source == pattern;
}

template <std::size_t N>
bool matches_any(std::string_view source, std::string_view const (&patterns)[N])
{
	return std::any_of(std::begin(patterns), std::end(patterns), [source] (std::string_view pattern) { return matches(source, pattern); });
}

} // anonymous namespace


front_kind catalog_kind(std::string_view source, bool home)
{
	source = short_source(source);
	if (matches_any(source, HANDHELD))
		return front_kind::HANDHELD;
	if (matches_any(source, PINBALL))
		return front_kind::PINBALL;
	if (matches_any(source, SLOTS))
		return front_kind::SLOT;
	return home ? front_kind::HOME : front_kind::ARCADE;
}


std::string catalog_system(std::string_view source, bool italian)
{
	source = short_source(source);
	for (system_name const &system : SYSTEMS)
		if (matches(source, system.source))
			return system.name;

	// no name of its own: with the rest of its maker's, as "Taito (others)"
	std::string_view const folder = source.substr(0, source.find('/'));
	if (folder.empty() || (folder == "misc") || (folder == "skeleton"))
		return italian ? "Vari" : "Various";
	std::string maker;
	for (system_name const &known : FOLDERS)
		if (folder == known.source)
			maker = known.name;
	if (maker.empty())
	{
		maker = folder;
		maker[0] = char(std::toupper(static_cast<unsigned char>(maker[0])));
	}
	return maker + (italian ? " (altri)" : " (others)");
}

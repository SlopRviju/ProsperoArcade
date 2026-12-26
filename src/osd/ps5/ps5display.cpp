// license:BSD-3-Clause
//============================================================
//
//  ps5display.cpp - the PS5's VideoOut port
//
//============================================================

#include "ps5display.h"
#include "ps5log.h"

#include <immintrin.h>
#include <sys/types.h>
#include <sys/event.h>

#include <algorithm>
#include <cstring>


namespace {

constexpr int DIRECT_MEMORY_TYPE_WC = 3;      // write-combined, GPU coherent
constexpr int DIRECT_MEMORY_PROT = 0x33;      // CPU read/write, GPU read/write
constexpr std::size_t DIRECT_MEMORY_ALIGN = 0x200000;

constexpr std::uint32_t ALPHA_OPAQUE = 0xff000000U;

} // anonymous namespace


std::unique_ptr<ps5_display> ps5_display::s_instance;


//============================================================
//  tiled layout
//============================================================

std::uint32_t ps5_display::tile_offset(unsigned x, unsigned y)
{
	auto const bit = [] (unsigned value, unsigned n) -> std::uint32_t { return (value >> n) & 1U; };
	return
			(bit(x, 0) << 0) |
			(bit(x, 1) << 1) |
			(bit(y, 0) << 2) |
			(bit(y, 1) << 3) |
			(bit(y, 2) << 4) |
			(bit(x, 2) << 5) |
			((bit(x, 3) ^ bit(y, 3)) << 6) |
			((bit(x, 4) ^ bit(y, 4)) << 7) |
			((bit(x, 6) ^ bit(y, 5)) << 8) |
			((bit(x, 5) ^ bit(y, 6)) << 9) |
			(bit(y, 3) << 10) |
			(bit(x, 4) << 11) |
			(bit(y, 6) << 12) |
			(bit(x, 6) << 13) |
			(bit(x, 7) << 14) |
			(bit(x, 8) << 15);
}


std::size_t ps5_display::tiled_buffer_pixels(unsigned width, unsigned height)
{
	std::size_t const last_band = std::size_t((height - 1) / TILE_HEIGHT) * TILE_HEIGHT * width;
	std::size_t const last_tile = std::size_t((width - 1) / TILE_WIDTH) * TILE_PIXELS;
	return last_band + last_tile + TILE_PIXELS;
}


void ps5_display::build_tile_tables()
{
	// every bit of the swizzle is an XOR of an X part and a Y part, so the
	// offset of a pixel is column_offset ^ row_offset plus its band base
	m_column_offset = std::make_unique<std::uint32_t[]>(m_width / 4);
	for (unsigned x = 0; x < m_width; x += 4)
		m_column_offset[x / 4] = (x / TILE_WIDTH) * TILE_PIXELS + tile_offset(x % TILE_WIDTH, 0);
	for (unsigned y = 0; y < TILE_HEIGHT; y++)
		m_row_offset[y] = tile_offset(0, y);
}


__attribute__((target("avx2")))
void ps5_display::tile_frame(std::uint32_t const *src, std::uint32_t *dst) const
{
	// four pixels of a row are contiguous, and rows 2n and 2n+1 sit next to
	// each other, so each 32-byte block holds a 4x2 pixel quad
	__m256i const alpha = _mm256_set1_epi32(int(ALPHA_OPAQUE));
	unsigned const groups = m_width / 4;
	std::uint32_t const *const columns = m_column_offset.get();

	for (unsigned y = 0; y < m_height; y += 2)
	{
		std::uint32_t *const band = dst + std::size_t(y / TILE_HEIGHT) * TILE_HEIGHT * m_width;
		std::uint32_t const row = m_row_offset[y % TILE_HEIGHT];
		std::uint32_t const *const src0 = src + std::size_t(y) * m_width;
		std::uint32_t const *const src1 = src0 + m_width;

		for (unsigned g = 0; g < groups; g++)
		{
			__m128i const lo = _mm_loadu_si128(reinterpret_cast<__m128i const *>(src0 + g * 4));
			__m128i const hi = _mm_loadu_si128(reinterpret_cast<__m128i const *>(src1 + g * 4));
			__m256i const quad = _mm256_or_si256(_mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1), alpha);
			_mm256_stream_si256(reinterpret_cast<__m256i *>(band + (columns[g] ^ row)), quad);
		}
	}
	_mm_sfence();
}


//============================================================
//  ps5_display construction/destruction
//============================================================

ps5_display::ps5_display(unsigned width, unsigned height)
	: m_width(width)
	, m_height(height)
	, m_handle(-1)
	, m_flip_queue(nullptr)
	, m_phys_addr(0)
	, m_phys_size(0)
	, m_back_buffer(0)
	, m_frame_id(0)
	, m_flip_pending(false)
{
	std::memset(m_buffers, 0, sizeof(m_buffers));
	std::fill(std::begin(m_row_offset), std::end(m_row_offset), 0U);
}


ps5_display::~ps5_display()
{
	shutdown();
}


ps5_display *ps5_display::open(unsigned width, unsigned height)
{
	if (s_instance)
	{
		if ((s_instance->m_width != width) || (s_instance->m_height != height))
			ps5_log("PS5 video: display already open at %ux%u, ignoring %ux%u\n", s_instance->m_width, s_instance->m_height, width, height);
		return s_instance.get();
	}

	if ((width % 4) || (height % 2) || !width || !height || (width > 3840) || (height > 2160))
	{
		ps5_log("PS5 video: unsupported resolution %ux%u\n", width, height);
		return nullptr;
	}

	std::unique_ptr<ps5_display> display(new ps5_display(width, height));
	if (!display->init())
		return nullptr;
	s_instance = std::move(display);
	return s_instance.get();
}


void ps5_display::close()
{
	s_instance.reset();
}


//============================================================
//  ps5_display::init
//============================================================

bool ps5_display::init()
{
	sceSystemServiceHideSplashScreen();

	m_handle = sceVideoOutOpen(SCE_USER_SERVICE_USER_ID_SYSTEM, 0, 0, nullptr);
	if (m_handle < 0)
	{
		ps5_log("PS5 video: sceVideoOutOpen failed (0x%08x)\n", unsigned(m_handle));
		return false;
	}

	// direct memory for the scan-out buffers
	std::size_t const buffer_bytes = (tiled_buffer_pixels(m_width, m_height) * 4 + DIRECT_MEMORY_ALIGN - 1) & ~(DIRECT_MEMORY_ALIGN - 1);
	m_phys_size = buffer_bytes * BUFFER_COUNT;
	int result = sceKernelAllocateMainDirectMemory(m_phys_size, DIRECT_MEMORY_ALIGN, DIRECT_MEMORY_TYPE_WC, &m_phys_addr);
	if (result)
	{
		ps5_log("PS5 video: direct memory allocation of %u bytes failed (0x%08x)\n", unsigned(m_phys_size), unsigned(result));
		m_phys_addr = 0;
		return false;
	}

	void *mapped = nullptr;
	result = sceKernelMapDirectMemory(&mapped, m_phys_size, DIRECT_MEMORY_PROT, 0, m_phys_addr, DIRECT_MEMORY_ALIGN);
	if (result)
	{
		ps5_log("PS5 video: direct memory mapping failed (0x%08x)\n", unsigned(result));
		return false;
	}
	std::memset(mapped, 0, m_phys_size);
	for (unsigned i = 0; i < BUFFER_COUNT; i++)
		m_buffers[i].data = reinterpret_cast<std::uint8_t *>(mapped) + i * buffer_bytes;

	// flip completion events
	result = sceKernelCreateEqueue(&m_flip_queue, "mame flip");
	if (result)
	{
		ps5_log("PS5 video: sceKernelCreateEqueue failed (0x%08x)\n", unsigned(result));
		m_flip_queue = nullptr;
		return false;
	}
	result = sceVideoOutAddFlipEvent(m_flip_queue, m_handle, nullptr);
	if (result)
	{
		ps5_log("PS5 video: sceVideoOutAddFlipEvent failed (0x%08x)\n", unsigned(result));
		return false;
	}
	sceVideoOutSetFlipRate(m_handle, 0);

	// register the scan-out buffers
	SceVideoOutBufferAttribute2 attribute;
	std::memset(&attribute, 0, sizeof(attribute));
	sceVideoOutSetBufferAttribute2(&attribute, SCE_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB, SCE_VIDEO_OUT_TILING_MODE_TILE, m_width, m_height, 0, 0, 0);
	result = sceVideoOutRegisterBuffers2(m_handle, 0, 0, m_buffers, BUFFER_COUNT, &attribute, 0, nullptr);
	if (result)
	{
		ps5_log("PS5 video: sceVideoOutRegisterBuffers2 failed (0x%08x)\n", unsigned(result));
		return false;
	}

	build_tile_tables();

	ps5_log("PS5 video: display open at %ux%u, %u bytes of scan-out memory\n", m_width, m_height, unsigned(m_phys_size));
	return true;
}


//============================================================
//  ps5_display::shutdown
//============================================================

void ps5_display::shutdown()
{
	if (m_flip_pending)
		wait_flip();

	if (m_flip_queue)
	{
		if (m_handle >= 0)
			sceVideoOutDeleteFlipEvent(m_flip_queue, m_handle);
		sceKernelDeleteEqueue(m_flip_queue);
		m_flip_queue = nullptr;
	}

	if (m_handle >= 0)
	{
		sceVideoOutClose(m_handle);
		m_handle = -1;
	}

	if (m_phys_addr)
	{
		sceKernelReleaseDirectMemory(m_phys_addr, m_phys_size);
		m_phys_addr = 0;
		m_phys_size = 0;
	}

	m_column_offset.reset();
}


//============================================================
//  ps5_display::wait_flip - wait for the outstanding flip
//============================================================

void ps5_display::wait_flip()
{
	struct kevent event;
	int count = 0;
	sceKernelWaitEqueue(m_flip_queue, &event, 1, &count, nullptr);
	m_flip_pending = false;
}


//============================================================
//  ps5_display::present
//============================================================

void ps5_display::present(std::uint32_t const *frame)
{
	// the back buffer stops being scanned out once the previous flip lands
	if (m_flip_pending)
		wait_flip();

	tile_frame(frame, reinterpret_cast<std::uint32_t *>(m_buffers[m_back_buffer].data));

	int const result = sceVideoOutSubmitFlip(m_handle, m_back_buffer, SCE_VIDEO_OUT_FLIP_MODE_VSYNC, m_frame_id++);
	if (result)
	{
		ps5_log("PS5 video: sceVideoOutSubmitFlip failed (0x%08x)\n", unsigned(result));
		return;
	}
	m_flip_pending = true;
	m_back_buffer = (m_back_buffer + 1) % BUFFER_COUNT;
}

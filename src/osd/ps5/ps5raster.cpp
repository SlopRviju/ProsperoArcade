// license:BSD-3-Clause
// copyright-holders:Aaron Giles
//============================================================
//
//  ps5raster.cpp - draws MAME's primitives, a band at a time
//
//  What is not the game's picture (menus, text, artwork,
//  vectors) must look as MAME's software renderer draws it, so
//  the arithmetic, and all of draw_line, follow its
//  rendersw.hxx, by Aaron Giles.
//
//  Scale2x is Andrea Mazzoleni's algorithm (www.scale2x.it),
//  written anew from its description.
//
//============================================================

#include "ps5raster.h"
#include "ps5tube.h"

#include "emu.h"
#include "render.h"

#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>


namespace {

constexpr int WEIGHT_ONE = 16384;

int nearest(float value)
{
	return int(std::floor(value + 0.5f));
}


unsigned tint(float value, float most = 256.0f)
{
	return unsigned(std::clamp(256.0f * value, 0.0f, most));
}


// MAME's 0xAARRGGBB and the display's 0xAABBGGRR, either way
inline std::uint32_t swap_red_blue(std::uint32_t pixel)
{
	return (pixel & 0xff00ff00U) | ((pixel >> 16) & 0xffU) | ((pixel & 0xffU) << 16);
}


inline std::uint32_t from_ycc(std::uint32_t y, std::uint32_t cb, std::uint32_t cr)
{
	auto const channel = [] (int value) { return std::uint32_t(std::clamp(value >> 8, 0, 255)); };
	int const common = 298 * int(y) - 56992;
	return 0xff000000U
			| (channel(common + 409 * int(cr)) << 16)
			| (channel(common - 100 * int(cb) - 208 * int(cr) + 91776) << 8)
			| channel(common + 516 * int(cb) - 13696);
}


// calls [use] with a function that reads the texel at a place inside the
// texture, as 0xAARRGGBB with its palette already applied
template <typename T>
void with_texels(render_primitive const &prim, T &&use)
{
	render_texinfo const &texture = prim.texture;
	rgb_t const *const palette = texture.palette;
	std::size_t const pitch = texture.rowpixels;
	auto const *const words = reinterpret_cast<std::uint16_t const *>(texture.base);
	auto const *const longs = reinterpret_cast<std::uint32_t const *>(texture.base);
	switch (PRIMFLAG_GET_TEXFORMAT(prim.flags))
	{
	case TEXFORMAT_PALETTE16:
		use([=] (int u, int v) -> std::uint32_t { return palette[words[v * pitch + u]]; });
		break;
	case TEXFORMAT_YUY16:
		use([=] (int u, int v) -> std::uint32_t
				{
					std::uint16_t const *const pair = words + v * pitch + (u & ~1);
					return from_ycc(pair[u & 1] >> 8, pair[0] & 0xff, pair[1] & 0xff);
				});
		break;
	default:
		if (palette)
			use([=] (int u, int v) -> std::uint32_t
					{
						std::uint32_t const pixel = longs[v * pitch + u];
						return (pixel & 0xff000000U)
								| ((std::uint32_t(palette[(pixel >> 16) & 0xff]) & 0xff) << 16)
								| ((std::uint32_t(palette[(pixel >> 8) & 0xff]) & 0xff) << 8)
								| (std::uint32_t(palette[pixel & 0xff]) & 0xff);
					});
		else
			use([=] (int u, int v) -> std::uint32_t { return longs[v * pitch + u]; });
		break;
	}
}


// one pixel out of four neighbours, for a whole row
template <typename Tap>
void scale_row(std::uint32_t const *from, Tap const *taps, int count, std::uint32_t *to)
{
	__m128i const order = _mm_setr_epi8(0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15);
	__m128i const half = _mm_set1_epi32(WEIGHT_ONE / 2);
	for (int x = 0; x < count; x++)
	{
		__m128i const four = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<__m128i const *>(from + taps[x].first)), order);
		__m256i const weights = _mm256_broadcastq_epi64(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(taps[x].weight)));
		__m256i const pairs = _mm256_madd_epi16(_mm256_cvtepu8_epi16(four), weights);
		__m128i const sums = _mm_hadd_epi32(_mm256_castsi256_si128(pairs), _mm256_extracti128_si256(pairs, 1));
		__m128i const values = _mm_srai_epi32(_mm_add_epi32(sums, half), 14);
		__m128i const words = _mm_packs_epi32(values, values);
		to[x] = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(words, words)));
	}
}


// the same down the columns: four rows into one
void mix_rows(std::uint32_t const *const from[4], std::int16_t const weight[4], int count, std::uint32_t *to)
{
	__m256i const zero = _mm256_setzero_si256(), half = _mm256_set1_epi16(16);
	__m256i weights[4];
	for (int i = 0; i < 4; i++)
		weights[i] = _mm256_set1_epi16(weight[i]);

	auto const eight =
			[&] (std::uint32_t const *const rows[4], int x)
			{
				__m256i low = half, high = half;
				for (int i = 0; i < 4; i++)
				{
					if (!weight[i])
						continue;
					__m256i const pixels = _mm256_loadu_si256(reinterpret_cast<__m256i const *>(rows[i] + x));
					low = _mm256_add_epi16(low, _mm256_mulhrs_epi16(_mm256_slli_epi16(_mm256_unpacklo_epi8(pixels, zero), 6), weights[i]));
					high = _mm256_add_epi16(high, _mm256_mulhrs_epi16(_mm256_slli_epi16(_mm256_unpackhi_epi8(pixels, zero), 6), weights[i]));
				}
				return _mm256_packus_epi16(_mm256_srai_epi16(low, 5), _mm256_srai_epi16(high, 5));
			};

	int x = 0;
	for ( ; x + 8 <= count; x += 8)
		_mm256_storeu_si256(reinterpret_cast<__m256i *>(to + x), eight(from, x));
	if (x < count)
	{
		std::uint32_t rest[4][8] = { }, result[8];
		std::uint32_t const *const rows[4] = { rest[0], rest[1], rest[2], rest[3] };
		for (int i = 0; i < 4; i++)
			std::copy(from[i] + x, from[i] + count, rest[i]);
		_mm256_storeu_si256(reinterpret_cast<__m256i *>(result), eight(rows, 0));
		std::copy(result, result + (count - x), to + x);
	}
}


inline std::uint32_t add_clamped(std::uint32_t a, std::uint32_t b)
{
	return std::min(a + b, 255U);
}

} // anonymous namespace


//============================================================
//  a game's screen
//============================================================

void ps5_raster::picture::resize(int w, int h)
{
	width = w;
	height = h;
	pixels.resize(std::size_t(stride()) * h);
}


void ps5_raster::picture::fill_margins(int y)
{
	std::uint32_t *const line = row(y);
	std::fill(line - MARGIN, line, line[0]);
	std::fill(line + width, line + width + MARGIN, line[width - 1]);
}


// [start] is where the first pixel begins and [step] how wide each one is, both
// in the source's pixels; the step is negative when the axis is mirrored
std::vector<ps5_raster::tap> &ps5_raster::make_taps(std::vector<tap> &taps, int count, double start, double step, bool smooth)
{
	taps.resize(count);
	for (int i = 0; i < count; i++)
	{
		double const a = start + i * step, b = a + step;
		double const low = std::min(a, b), high = std::max(a, b);
		tap &out = taps[i];
		double weight[4];
		if (smooth && (high - low <= 1.0))
		{
			// Catmull-Rom
			double const middle = (low + high) / 2 - 0.5, whole = std::floor(middle), t = middle - whole;
			out.first = int(whole) - 1;
			weight[0] = ((-0.5 * t + 1.0) * t - 0.5) * t;
			weight[1] = (1.5 * t - 2.5) * t * t + 1.0;
			weight[2] = ((-1.5 * t + 2.0) * t + 0.5) * t;
			weight[3] = (0.5 * t - 0.5) * t * t;
		}
		else
		{
			// as much of each as the new pixel covers
			out.first = int(std::floor(low + 1e-6));
			for (int k = 0; k < 4; k++)
				weight[k] = std::max(std::min(high, out.first + k + 1.0) - std::max(low, double(out.first + k)), 0.0);
		}

		double const sum = weight[0] + weight[1] + weight[2] + weight[3];
		int total = 0, most = 0;
		for (int k = 0; k < 4; k++)
		{
			out.weight[k] = std::int16_t(std::lround(weight[k] * WEIGHT_ONE / sum));
			total += out.weight[k];
			if (out.weight[k] > out.weight[most])
				most = k;
		}
		out.weight[most] = std::int16_t(out.weight[most] + WEIGHT_ONE - total);
	}
	return taps;
}


bool ps5_raster::prepare_picture(render_primitive const &prim, picture &out, ps5_filter filter, ps5_tube tube)
{
	// only what covers all that is behind it
	unsigned const format = PRIMFLAG_GET_TEXFORMAT(prim.flags), blend = PRIMFLAG_GET_BLENDMODE(prim.flags);
	if (!PRIMFLAG_GET_SCREENTEX(prim.flags) || PRIMFLAG_GET_TEXWRAP(prim.flags) || (prim.color.a < 1.0f)
			|| ((format != TEXFORMAT_PALETTE16) && (format != TEXFORMAT_YUY16) && (format != TEXFORMAT_RGB32))
			|| ((blend != BLENDMODE_NONE) && (blend != BLENDMODE_ALPHA)))
		return false;

	float const wide = prim.bounds.x1 - prim.bounds.x0, high = prim.bounds.y1 - prim.bounds.y0;
	int const first_x = nearest(prim.bounds.x0), first_y = nearest(prim.bounds.y0);
	out.left = std::clamp(first_x, 0, m_width);
	out.right = std::clamp(nearest(prim.bounds.x1), 0, m_width);
	out.top = std::clamp(first_y, 0, m_height);
	out.bottom = std::clamp(nearest(prim.bounds.y1), 0, m_height);
	if ((out.left >= out.right) || (out.top >= out.bottom) || !prim.texture.width || !prim.texture.height)
		return false;

	// a monitor on its side has the texture's rows going down the screen
	auto const &corner = prim.texcoords;
	bool const turned = std::fabs(corner.tr.v - corner.tl.v) > std::fabs(corner.tr.u - corner.tl.u);
	int const width = prim.texture.width, height = prim.texture.height;
	out.resize(turned ? height : width, turned ? width : height);

	unsigned const red = tint(prim.color.r), green = tint(prim.color.g), blue = tint(prim.color.b);
	bool const plain = (red & green & blue) == 256;
	with_texels(prim, [&] (auto const &texel)
			{
				constexpr int ROWS = 32;
				m_pool.run(unsigned(out.height + ROWS - 1) / ROWS, [&] (unsigned part, unsigned)
						{
							int const end = std::min(int(part + 1) * ROWS, out.height);
							for (int y = int(part) * ROWS; y < end; y++)
							{
								std::uint32_t *const to = out.row(y);
								if (turned)
									for (int x = 0; x < out.width; x++)
										to[x] = swap_red_blue(texel(y, x));
								else
									for (int x = 0; x < out.width; x++)
										to[x] = swap_red_blue(texel(x, y));
								if (!plain)
									for (int x = 0; x < out.width; x++)
										to[x] = (((to[x] & 0xff) * red) >> 8)
												| (((((to[x] >> 8) & 0xff) * green) >> 8) << 8)
												| (((((to[x] >> 16) & 0xff) * blue) >> 8) << 16);
								out.fill_margins(y);
							}
						});
			});

	// twice is enough to round what a game of the time drew by hand; bigger
	// pictures need less, and take longer
	double across = turned ? (corner.tl.v * height) : (corner.tl.u * width);
	double across_step = (turned ? ((corner.tr.v - corner.tl.v) * height) : ((corner.tr.u - corner.tl.u) * width)) / wide;
	double down = turned ? (corner.tl.u * width) : (corner.tl.v * height);
	double down_step = (turned ? ((corner.bl.u - corner.tl.u) * width) : ((corner.bl.v - corner.tl.v) * height)) / high;
	double doubled = 1;
	if (filter == ps5_filter::ROUNDED)
	{
		for (int i = 0; (i < 2) && (out.width * out.height <= 480 * 400 * (i ? 2 : 1)) && (std::fabs(across_step) < 0.75); i++)
		{
			if ((tube != ps5_tube::OFF) && (std::max(std::fabs(across_step), std::fabs(down_step)) > 0.5))
				break;                  // a monitor only makes pictures bigger
			double_picture(out, m_spare);
			std::swap(out.pixels, m_spare.pixels);
			std::swap(out.width, m_spare.width);
			std::swap(out.height, m_spare.height);
			across *= 2;
			across_step *= 2;
			down *= 2;
			down_step *= 2;
			doubled *= 2;
		}
	}

	across += (out.left - first_x) * across_step;
	down += (out.top - first_y) * down_step;
	bool const smooth = filter != ps5_filter::SHARP;

	// a monitor needs all of the picture, bigger than it was
	out.tube = ps5_tube::OFF;
	int const count = out.right - out.left, rows = out.bottom - out.top;
	if ((tube != ps5_tube::OFF) && (first_x == out.left) && (first_y == out.top) && (nearest(prim.bounds.x1) == out.right) && (nearest(prim.bounds.y1) == out.bottom)
			&& (count >= 160) && (rows >= 120) && (out.height >= 2) && (std::fabs(across_step) <= 1.0) && (std::fabs(down_step) <= 1.0))
	{
		out.tube = tube;
		out.container = prim.container;
		out.turned = turned;
		out.wide_width = (count < 2000) ? (count * 2) : count;
		out.doubled = float(doubled);
		out.middle_u = float(across + across_step * count / 2);
		out.half_u = float(across_step * count / 2);
		out.middle_v = float(down + down_step * rows / 2);
		out.half_v = float(down_step * rows / 2);

		// lines too close to tell apart would only make patterns
		double const line = doubled / std::fabs(turned ? across_step : down_step);
		out.gaps = float(0.50 * std::clamp((line - 1.8) / 1.6, 0.0, 1.0));

		for (tap &entry : make_taps(out.across, out.wide_width, across, across_step * count / out.wide_width, smooth))
			entry.first = std::clamp(entry.first, -picture::MARGIN, out.width);
		out.wide.resize(std::size_t(out.wide_width) * out.height);
		constexpr int ROWS = 16;
		m_pool.run(unsigned(out.height + ROWS - 1) / ROWS, [&out] (unsigned part, unsigned)
				{
					for (int y = int(part) * ROWS; y < std::min(int(part + 1) * ROWS, out.height); y++)
						scale_row(out.row(y), out.across.data(), out.wide_width, &out.wide[std::size_t(y) * out.wide_width]);
				});
		if (!out.front || (out.front->width != count) || (out.front->height != rows) || (out.front->tube != tube))
			out.front = make_glass(count, rows, tube);
		prepare_phosphors(turned);
		return true;
	}
	for (tap &entry : make_taps(out.across, out.right - out.left, across, across_step, smooth))
		entry.first = std::clamp(entry.first, -picture::MARGIN, out.width);
	make_taps(out.down, out.bottom - out.top, down, down_step, smooth);
	return true;
}


// Scale2x: a corner takes its neighbours' colour when the two agree
void ps5_raster::double_picture(picture &from, picture &to)
{
	to.resize(from.width * 2, from.height * 2);
	constexpr int ROWS = 16;
	m_pool.run(unsigned(from.height + ROWS - 1) / ROWS, [&] (unsigned part, unsigned)
			{
				int const end = std::min(int(part + 1) * ROWS, from.height), width = from.width;
				for (int y = int(part) * ROWS; y < end; y++)
				{
					std::uint32_t const *const above = from.row(std::max(y - 1, 0));
					std::uint32_t const *const here = from.row(y);
					std::uint32_t const *const below = from.row(std::min(y + 1, from.height - 1));
					std::uint32_t *const upper = to.row(y * 2), *const lower = to.row(y * 2 + 1);
					for (int x = 0; x < width; x++)
					{
						std::uint32_t const up = above[x], down = below[x], left = here[x - 1], right = here[x + 1], same = here[x];
						bool const edge = (up != down) & (left != right);
						upper[x * 2] = (edge & (left == up)) ? left : same;
						upper[x * 2 + 1] = (edge & (up == right)) ? right : same;
						lower[x * 2] = (edge & (left == down)) ? left : same;
						lower[x * 2 + 1] = (edge & (down == right)) ? right : same;
					}
					to.fill_margins(y * 2);
					to.fill_margins(y * 2 + 1);
				}
			});
}


void ps5_raster::draw_picture(picture const &from, int top, int bottom, std::uint32_t *rows, scratch &space) const
{
	// rows are widened when they are first needed; the next ones down the
	// screen nearly always need the same
	constexpr int KEPT = 4;
	int const count = from.right - from.left;
	std::size_t const pitch = std::size_t(count) + 8;
	space.rows.resize(pitch * KEPT);
	int kept[KEPT] = { -1, -1, -1, -1 };
	for (int y = std::max(top, from.top); y < std::min(bottom, from.bottom); y++)
	{
		tap const &mix = from.down[y - from.top];
		std::uint32_t const *source[4];
		int only = -1;
		for (int i = 0; i < 4; i++)
		{
			int const line = std::clamp(mix.first + i, 0, from.height - 1), slot = line % KEPT;
			source[i] = &space.rows[pitch * slot];
			if (mix.weight[i] && (kept[slot] != line))
			{
				scale_row(from.row(line), from.across.data(), count, &space.rows[pitch * slot]);
				kept[slot] = line;
			}
			if (mix.weight[i] == WEIGHT_ONE)
				only = i;
		}
		std::uint32_t *const to = rows + std::size_t(y - top) * m_width + from.left;
		if (only >= 0)
			std::copy(source[only], source[only] + count, to);
		else
			mix_rows(source, mix.weight, count, to);
	}
}


//============================================================
//  an arcade monitor
//============================================================

std::shared_ptr<ps5_raster::glass const> ps5_raster::make_glass(int width, int height, ps5_tube tube) const
{
	auto const result = std::make_shared<glass>();
	glass &made = *result;
	made.width = width;
	made.height = height;
	made.tube = tube;
	made.light.resize(std::size_t(width) * height);
	ps5_tube_shape const shape = ps5_tube_shape::of(tube);
	m_pool.run(unsigned(height), [&made, &shape, width, height] (unsigned row, unsigned)
			{
				float const y = row + 0.5f - height / 2.0f, ny = 2 * y / height;
				for (int column = 0; column < width; column++)
				{
					float const x = column + 0.5f - width / 2.0f, nx = 2 * x / width;
					float const cover = std::clamp(0.5f - shape.distance(x, y, float(width), float(height)), 0.0f, 1.0f);
					float const far = (nx * nx + ny * ny) / 2;
					made.light[std::size_t(row) * width + column] = std::uint8_t(std::lround(255.0f * cover * (1 - shape.shade * far * far)));
				}
			});
	return result;
}


// stripes of the three colours, along the monitor's lines.  They are for eight
// pixels at a time, in the order these are unpacked in
void ps5_raster::prepare_phosphors(bool turned)
{
	int const width = m_width, dot = (m_height > 1080) ? 2 : 1, stripes = dot * 3;
	if ((m_phosphors_width[turned] == width) && (m_phosphors_dot[turned] == dot))
		return;
	m_phosphors_width[turned] = width;
	m_phosphors_dot[turned] = dot;

	// the light the gaps and the stripes take away is given back, or nearly
	constexpr float LIT = 1.52f, UNLIT = 0.98f;
	int const eights = (width + 7) / 8, rows = turned ? stripes : 1;
	std::vector<std::int16_t> &to = m_phosphors[turned];
	to.assign(std::size_t(eights) * 32 * rows, 0);
	static constexpr int ORDER[] = { 0, 1, 4, 5, 2, 3, 6, 7 };
	for (int row = 0; row < rows; row++)
		for (int x = 0; x < eights * 8; x++)
			for (int channel = 0; channel < 4; channel++)
			{
				int const stripe = ((turned ? row : (x / 8 * 8 + ORDER[x % 8])) % stripes) / dot;
				to[(std::size_t(row) * eights * 8 + x) * 4 + channel] = std::int16_t(16384 * ((stripe == channel) ? LIT : UNLIT));
			}
}


// what a game shows over its picture (a crosshair) goes where the bent glass
// has that point; false when there is nothing to move
bool ps5_raster::on_the_glass(render_primitive const &prim, float &x, float &y) const
{
	for (item const &before : m_items)
	{
		if ((before.picture < 0) || !prim.container)
			continue;
		picture const &under = m_pictures[before.picture];
		float const w = float(under.right - under.left), h = float(under.bottom - under.top);
		if ((under.tube != ps5_tube::CURVED) || (under.container != prim.container)
				|| (prim.bounds.x1 - prim.bounds.x0 > w / 4) || (prim.bounds.y1 - prim.bounds.y0 > h / 4))
			continue;
		ps5_tube_shape const shape = ps5_tube_shape::of(under.tube);
		float const u = ((prim.bounds.x0 + prim.bounds.x1) / 2 - under.left) * 2 / w - 1, v = ((prim.bounds.y0 + prim.bounds.y1) / 2 - under.top) * 2 / h - 1;
		float at_x = u, at_y = v;
		for (int i = 0; i < 4; i++)
		{
			float const next = u / (1 + shape.bend_x * at_y * at_y);
			at_y = v / (1 + shape.bend_y * at_x * at_x);
			at_x = next;
		}
		x = (at_x - u) * w / 2;
		y = (at_y - v) * h / 2;
		return true;
	}
	return false;
}


// for every pixel, where on the bent glass it is; there, the two nearest rows
// of the picture, darker the further from both
void ps5_raster::draw_tube(picture const &from, int top, int bottom, std::uint32_t *rows, scratch &space) const
{
	int const count = from.right - from.left, height = from.bottom - from.top, eights = (count + 7) / 8;
	std::vector<std::uint8_t> const &light = from.front->light;
	std::vector<std::int16_t> const &phosphors = m_phosphors[from.turned];
	int const stripes = m_phosphors_dot[from.turned] * 3;
	ps5_tube_shape const shape = ps5_tube_shape::of(from.tube);
	space.rows.resize(std::size_t(eights) * 8);

	__m256 const one = _mm256_set1_ps(1.0f), half = _mm256_set1_ps(0.5f), full = _mm256_set1_ps(32767.0f);
	__m256i const zero = _mm256_setzero_si256(), both = _mm256_set1_epi32(0x00010001), whole = _mm256_set1_epi16(32767);
	__m256i const width = _mm256_set1_epi32(from.wide_width), last_column = _mm256_set1_epi32(from.wide_width - 1);
	__m256 const last_row = _mm256_set1_ps(float(from.height) - 1.001f);
	__m256 const step = _mm256_set1_ps(2.0f / count), eight = _mm256_set1_ps(16.0f / count);
	__m256i const bloom = _mm256_set1_epi16(std::int16_t(32767 * 0.62f)), round = _mm256_set1_epi16(64);
	float const line_u = from.half_u / from.doubled, first_line_u = from.middle_u / from.doubled - 0.5f;
	for (int y = std::max(top, from.top); y < std::min(bottom, from.bottom); y++)
	{
		int const row = y - from.top;
		float const ny = (row + 0.5f) * 2 / height - 1, stretch = 1 + shape.bend_x * ny * ny;
		__m256 const v_middle = _mm256_set1_ps(from.middle_v + from.half_v * ny - 0.5f), v_bend = _mm256_set1_ps(from.half_v * ny * shape.bend_y);
		__m256 const wider = _mm256_set1_ps(stretch), column = _mm256_set1_ps(from.wide_width / 2.0f);
		std::uint8_t const *const shade = &light[std::size_t(row) * count];
		std::int16_t const *const mask = &phosphors[from.turned ? (std::size_t(row % stripes) * ((m_width + 7) / 8) * 32) : 0];
		__m256 x = _mm256_add_ps(_mm256_mul_ps(_mm256_setr_ps(0.5f, 1.5f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f, 7.5f), step), _mm256_set1_ps(-1.0f));
		for (int part = 0; part < eights; part++, x = _mm256_add_ps(x, eight))
		{
			alignas(8) std::uint8_t shades[8] = { };
			std::copy_n(shade + part * 8, std::min(8, count - part * 8), shades);
			__m256i const level = _mm256_slli_epi32(_mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<__m128i const *>(shades))), 7);

			// where
			__m256 const u = _mm256_mul_ps(x, wider);
			__m256 const v = _mm256_add_ps(v_middle, _mm256_mul_ps(v_bend, _mm256_mul_ps(x, x)));
			__m256 const inside = _mm256_min_ps(_mm256_max_ps(v, _mm256_setzero_ps()), last_row);
			__m256i const line = _mm256_cvttps_epi32(inside);
			__m256 const between = _mm256_sub_ps(inside, _mm256_cvtepi32_ps(line));
			__m256i const at = _mm256_min_epi32(_mm256_max_epi32(_mm256_cvttps_epi32(_mm256_mul_ps(_mm256_add_ps(u, one), column)), zero), last_column);
			__m256i const place = _mm256_add_epi32(_mm256_mullo_epi32(line, width), at);
			int const *const base = reinterpret_cast<int const *>(from.wide.data());
			__m256i const above = _mm256_i32gather_epi32(base, place, 4), below = _mm256_i32gather_epi32(base + from.wide_width, place, 4);

			// how much of each, and how far from a line's middle
			__m256 const ease = _mm256_mul_ps(_mm256_mul_ps(between, between), _mm256_sub_ps(_mm256_set1_ps(3.0f), _mm256_add_ps(between, between)));
			__m256i const share = _mm256_mullo_epi32(_mm256_cvttps_epi32(_mm256_mul_ps(ease, full)), both);
			__m256 lines = from.turned
					? _mm256_add_ps(_mm256_mul_ps(u, _mm256_set1_ps(line_u)), _mm256_set1_ps(first_line_u))
					: _mm256_sub_ps(_mm256_mul_ps(_mm256_add_ps(v, half), _mm256_set1_ps(1 / from.doubled)), half);
			lines = _mm256_sub_ps(lines, _mm256_floor_ps(lines));
			__m256 const middle = _mm256_mul_ps(_mm256_mul_ps(_mm256_set1_ps(4.0f), lines), _mm256_sub_ps(one, lines));
			__m256 const gap = _mm256_mul_ps(_mm256_mul_ps(middle, middle), _mm256_set1_ps(from.gaps));
			__m256i const dark = _mm256_mullo_epi32(_mm256_cvttps_epi32(_mm256_mul_ps(gap, full)), both);
			__m256i const shaded = _mm256_mullo_epi32(level, both);

			// bright lines are wider: less of the gap is left between them
			auto const mix =
					[&] (__m256i a, __m256i b, __m256i amount, __m256i darkness, __m256i glass, __m256i stripe)
					{
						a = _mm256_slli_epi16(a, 7);
						b = _mm256_slli_epi16(b, 7);
						__m256i const color = _mm256_add_epi16(a, _mm256_mulhrs_epi16(_mm256_sub_epi16(b, a), amount));
						__m256i const lost = _mm256_sub_epi16(darkness, _mm256_mulhrs_epi16(_mm256_mulhrs_epi16(darkness, bloom), color));
						__m256i const lined = _mm256_mulhrs_epi16(color, _mm256_sub_epi16(whole, lost));
						__m256i const lit = _mm256_mulhrs_epi16(lined, _mm256_mulhrs_epi16(stripe, glass));
						return _mm256_srai_epi16(_mm256_adds_epi16(_mm256_adds_epi16(lit, lit), round), 7);
					};
			__m256i const low = mix(_mm256_unpacklo_epi8(above, zero), _mm256_unpacklo_epi8(below, zero), _mm256_unpacklo_epi32(share, share),
					_mm256_unpacklo_epi32(dark, dark), _mm256_unpacklo_epi32(shaded, shaded), _mm256_loadu_si256(reinterpret_cast<__m256i const *>(mask + part * 32)));
			__m256i const high = mix(_mm256_unpackhi_epi8(above, zero), _mm256_unpackhi_epi8(below, zero), _mm256_unpackhi_epi32(share, share),
					_mm256_unpackhi_epi32(dark, dark), _mm256_unpackhi_epi32(shaded, shaded), _mm256_loadu_si256(reinterpret_cast<__m256i const *>(mask + part * 32 + 16)));
			_mm256_storeu_si256(reinterpret_cast<__m256i *>(&space.rows[std::size_t(part) * 8]), _mm256_packus_epi16(low, high));
		}
		std::copy_n(space.rows.data(), count, rows + std::size_t(y - top) * m_width + from.left);
	}
}


//============================================================
//  a bezel
//============================================================

void ps5_overlay::find_runs()
{
	runs.clear();
	rows.clear();
	for (int y = 0; y < height; y++)
	{
		rows.push_back(unsigned(runs.size()));
		std::uint32_t const *const row = &pixels[std::size_t(y) * width];
		for (int x = 0; x < width; )
		{
			unsigned const cover = row[x] >> 24;
			int const from = x;
			while ((x < width) && (((row[x] >> 24) == 255) == (cover == 255)) && (((row[x] >> 24) == 0) == (cover == 0)))
				x++;
			if (cover)
				runs.push_back(run{ from, x, cover == 255 });
		}
	}
	rows.push_back(unsigned(runs.size()));
}


void ps5_raster::draw_overlay(ps5_overlay const &from, int top, int bottom, std::uint32_t *rows) const
{
	for (int y = top; y < std::min(bottom, from.height); y++)
	{
		std::uint32_t const *const row = &from.pixels[std::size_t(y) * from.width];
		std::uint32_t *const to = rows + std::size_t(y - top) * m_width;
		for (unsigned i = from.rows[y]; i < from.rows[y + 1]; i++)
		{
			ps5_overlay::run const &run = from.runs[i];
			if (run.solid)
				std::copy(row + run.from, row + run.to, to + run.from);
			else
				for (int x = run.from; x < run.to; x++)
				{
					std::uint32_t const keep = 256 - ((row[x] >> 24) + (row[x] >> 31)), under = to[x];
					std::uint32_t const red_blue = ((((under & 0xff00ffU) * keep) >> 8) & 0xff00ffU), green = ((((under & 0x00ff00U) * keep) >> 8) & 0x00ff00U);
					to[x] = (row[x] & 0xffffffU) + (red_blue | green);
				}
		}
	}
}


//============================================================
//  everything else
//============================================================

void ps5_raster::draw_rect(render_primitive const &prim, int top, int bottom, std::uint32_t *rows) const
{
	int const left = std::clamp(nearest(prim.bounds.x0), 0, m_width), right = std::clamp(nearest(prim.bounds.x1), 0, m_width);
	int const first = std::max(nearest(prim.bounds.y0), top), last = std::min(nearest(prim.bounds.y1), bottom);
	bool const solid = (PRIMFLAG_GET_BLENDMODE(prim.flags) == BLENDMODE_NONE) || (prim.color.a >= 1.0f);
	float const alpha = solid ? 1.0f : prim.color.a;
	if (alpha < 0.0001f)
		return;

	std::uint32_t const r = tint(prim.color.r * alpha, 255.0f), g = tint(prim.color.g * alpha, 255.0f), b = tint(prim.color.b * alpha, 255.0f);
	std::uint32_t const keep = tint(1.0f - alpha), color = r | (g << 8) | (b << 16);
	for (int y = first; y < last; y++)
	{
		std::uint32_t *const to = rows + std::size_t(y - top) * m_width;
		if (solid)
			for (int x = left; x < right; x++)
				to[x] = color;
		else
			for (int x = left; x < right; x++)
			{
				std::uint32_t const red_blue = ((((to[x] & 0xff00ffU) * keep) >> 8) & 0xff00ffU) + (color & 0xff00ffU);
				std::uint32_t const green = ((((to[x] & 0x00ff00U) * keep) >> 8) & 0x00ff00U) + (color & 0x00ff00U);
				to[x] = red_blue | green;
			}
	}
}


void ps5_raster::draw_quad(render_primitive const &prim, int top, int bottom, std::uint32_t *rows, scratch &space) const
{
	int const width = prim.texture.width, height = prim.texture.height;
	float const wide = prim.bounds.x1 - prim.bounds.x0, high = prim.bounds.y1 - prim.bounds.y0;
	int const left = std::clamp(nearest(prim.bounds.x0), 0, m_width), right = std::clamp(nearest(prim.bounds.x1), 0, m_width);
	int const origin = std::clamp(nearest(prim.bounds.y0), 0, m_height);
	int const first = std::max(origin, top), last = std::min(nearest(prim.bounds.y1), bottom);
	if ((left >= right) || (first >= last) || (width <= 0) || (height <= 0))
		return;

	// steps through the texture, in 1/65536ths of a texel
	auto const &corner = prim.texcoords;
	auto const fixed = [] (float size, float amount) { return nearest(65536.0f * size * amount); };
	int const dudx = fixed(width, (corner.tr.u - corner.tl.u) / wide), dvdx = fixed(height, (corner.tr.v - corner.tl.v) / wide);
	int const dudy = fixed(width, (corner.bl.u - corner.tl.u) / high), dvdy = fixed(height, (corner.bl.v - corner.tl.v) / high);
	int const start_u = fixed(width, corner.tl.u) + (dudx + dudy) / 2, start_v = fixed(height, corner.tl.v) + (dvdx + dvdy) / 2;

	unsigned const format = PRIMFLAG_GET_TEXFORMAT(prim.flags), blend = PRIMFLAG_GET_BLENDMODE(prim.flags);
	bool const converted = (format == TEXFORMAT_PALETTE16) || (format == TEXFORMAT_YUY16);
	bool const see_through = (format == TEXFORMAT_ARGB32) && (blend != BLENDMODE_NONE);
	bool const wrap = PRIMFLAG_GET_TEXWRAP(prim.flags);

	// colours are swapped with the texels
	std::uint32_t const red = tint(prim.color.r), green = tint(prim.color.g), blue = tint(prim.color.b), alpha = tint(prim.color.a);

	int const count = right - left;
	space.span.resize(count);
	std::uint32_t *const span = space.span.data();
	for (int y = first; y < last; y++)
	{
		int const row_u = start_u + (y - origin) * dudy, row_v = start_v + (y - origin) * dvdy;
		with_texels(prim, [=] (auto const &texel)
				{
					int u = row_u, v = row_v;
					if (wrap)
						for (int x = 0; x < count; x++, u += dudx, v += dvdx)
						{
							int const column = (u >> 16) % width, line = (v >> 16) % height;
							span[x] = swap_red_blue(texel(column + ((column < 0) ? width : 0), line + ((line < 0) ? height : 0)));
						}
					else if (!dvdx)
					{
						int const line = std::clamp(v >> 16, 0, height - 1);
						for (int x = 0; x < count; x++, u += dudx)
							span[x] = swap_red_blue(texel(std::clamp(u >> 16, 0, width - 1), line));
					}
					else
						for (int x = 0; x < count; x++, u += dudx, v += dvdx)
							span[x] = swap_red_blue(texel(std::clamp(u >> 16, 0, width - 1), std::clamp(v >> 16, 0, height - 1)));
				});

		std::uint32_t *const to = rows + std::size_t(y - top) * m_width + left;
		if (blend == BLENDMODE_RGB_MULTIPLY)
		{
			std::uint32_t const r = tint(prim.color.r * prim.color.a), g = tint(prim.color.g * prim.color.a), b = tint(prim.color.b * prim.color.a);
			for (int x = 0; x < count; x++)
			{
				std::uint32_t const pixel = span[x], under = to[x];
				std::uint32_t const result = (((pixel & 0xff) * r * (under & 0xff)) >> 16)
						| ((((pixel >> 8) & 0xff) * g * ((under >> 8) & 0xff)) >> 16 << 8)
						| ((((pixel >> 16) & 0xff) * b * ((under >> 16) & 0xff)) >> 16 << 16);
				to[x] = (converted && ((pixel & 0xffffffU) == 0xffffffU)) ? under : result;
			}
		}
		else if (blend == BLENDMODE_ADD)
		{
			for (int x = 0; x < count; x++)
			{
				std::uint32_t const pixel = span[x], under = to[x];
				std::uint32_t const cover = (see_through ? (pixel >> 24) : 256U) * alpha;
				to[x] = add_clamped(((pixel & 0xff) * red * cover) >> 24, under & 0xff)
						| (add_clamped((((pixel >> 8) & 0xff) * green * cover) >> 24, (under >> 8) & 0xff) << 8)
						| (add_clamped((((pixel >> 16) & 0xff) * blue * cover) >> 24, (under >> 16) & 0xff) << 16);
			}
		}
		else if (!see_through && (prim.color.a >= 1.0f) && ((red & green & blue) == 256))
		{
			std::copy(span, span + count, to);
		}
		else if (see_through || (prim.color.a >= 0.0001f))
		{
			for (int x = 0; x < count; x++)
			{
				std::uint32_t const pixel = span[x], under = to[x];
				std::uint32_t const cover = (see_through ? (pixel >> 24) : 256U) * alpha, rest = (0x10000U - cover) << 8;
				to[x] = (((pixel & 0xff) * red * cover + (under & 0xff) * rest) >> 24)
						| ((((pixel >> 8) & 0xff) * green * cover + ((under >> 8) & 0xff) * rest) >> 24 << 8)
						| ((((pixel >> 16) & 0xff) * blue * cover + ((under >> 16) & 0xff) * rest) >> 24 << 16);
			}
		}
	}
}


void ps5_raster::draw_line(render_primitive const &prim, int top, int bottom, std::uint32_t *rows) const
{
	auto const fixed = [] (float value) { return int(value * 65536.0f); };
	auto const channel = [&prim] (float value) { return std::uint32_t(std::clamp(int(255.0f * value * prim.color.a), 0, 255)); };
	std::uint32_t const red = channel(prim.color.r), green = channel(prim.color.g), blue = channel(prim.color.b);

	// lines are light: they add up
	auto const plot =
			[=, this] (int x, int y, unsigned level)
			{
				if ((x < 0) || (x >= m_width) || (y < top) || (y >= bottom))
					return;
				std::uint32_t &pixel = rows[std::size_t(y - top) * m_width + x];
				pixel = add_clamped((red * level) >> 8, pixel & 0xff)
						| (add_clamped((green * level) >> 8, (pixel >> 8) & 0xff) << 8)
						| (add_clamped((blue * level) >> 8, (pixel >> 16) & 0xff) << 16);
			};

	int x1 = fixed(prim.bounds.x0), y1 = fixed(prim.bounds.y0), x2 = fixed(prim.bounds.x1), y2 = fixed(prim.bounds.y1);
	if (PRIMFLAG_GET_ANTIALIAS(prim.flags))
	{
		int const beam = std::max(fixed(prim.width), 0x10000);
		bool const flat = std::abs(x1 - x2) >= std::abs(y1 - y2);
		if (!flat)
		{
			std::swap(x1, y1);
			std::swap(x2, y2);
		}

		// along the longer axis a pixel at a time; the beam is that much wider
		// across the other as the line is steeper
		int const length = std::abs(x2 - x1), direction = (x1 <= x2) ? 1 : -1;
		std::int64_t const slope = length ? ((std::int64_t(y2 - y1) * 65536) / length) : 0;
		double const ratio = double(slope) / 65536.0;
		int const across = int(beam * std::sqrt(1.0 + ratio * ratio));
		int const end = x2 >> 16, start = x1 >> 16, steps = std::abs(end - start);
		std::int64_t const from = y1 - (across >> 1);

		// upright lines only need the steps inside the band
		int first = 0, last = steps;
		if (!flat)
		{
			first = std::max(first, (direction > 0) ? (top - start) : (start - bottom + 1));
			last = std::min(last, (direction > 0) ? (bottom - 1 - start) : (start - top));
		}
		for (int step = first; step <= last; step++)
		{
			int const along = start + step * direction;
			std::int64_t const place = from + slope * step;
			int at = int(place >> 16);
			int left = across;
			if (flat && ((at >= bottom) || (((place + across) >> 16) < top)))
				continue;
			auto const dot = [&plot, flat, along] (int position, unsigned level) { flat ? plot(along, position, level) : plot(position, along, level); };
			dot(at++, 0xff & (~unsigned(place) >> 8));
			left -= 0x10000 - int(place & 0xffff);
			unsigned const remainder = (left >> 8) & 0xff;
			for (left >>= 16; left > 0; left--)
				dot(at++, 256);
			dot(at, remainder);
		}
	}
	else
	{
		x1 = (x1 + 0x8000) >> 16;
		y1 = (y1 + 0x8000) >> 16;
		x2 = (x2 + 0x8000) >> 16;
		y2 = (y2 + 0x8000) >> 16;
		int const dx = std::abs(x1 - x2), dy = std::abs(y1 - y2);
		int const sx = (x1 <= x2) ? 1 : -1, sy = (y1 <= y2) ? 1 : -1;
		bool const flat = dx >= dy;
		int spare = (flat ? dx : dy) / 2;
		for (;;)
		{
			plot(x1, y1, 256);
			if (flat ? (x1 == x2) : (y1 == y2))
				break;
			(flat ? x1 : y1) += flat ? sx : sy;
			spare -= flat ? dy : dx;
			if (spare < 0)
			{
				(flat ? y1 : x1) += flat ? sy : sx;
				spare += flat ? dx : dy;
			}
		}
	}
}


//============================================================
//  a frame
//============================================================

ps5_raster::ps5_raster(ps5_pool &pool)
	: m_pool(pool)
	, m_width(0)
	, m_height(0)
	, m_scratch(pool.workers())
{
}


bool ps5_raster::find_screens(render_primitive_list &list, render_container const *menus, std::vector<ps5_box> &screens)
{
	screens.clear();
	std::vector<render_container const *> known;
	bool good = true;
	for (render_primitive &prim : list)
	{
		if (prim.type != render_primitive::QUAD)
			continue;
		if ((prim.flags & PRIMFLAG_TYPE_MASK) != PRIMFLAG_TYPE_QUAD)
		{
			// not from a container, whatever it says: artwork, or the black
			// that MAME puts where there is nothing
			prim.container = nullptr;
			good = good && !prim.texture.base;
			continue;
		}

		// MAME's own renderers tell a monitor's picture by these flags too
		if ((prim.container == menus) || !(PRIMFLAG_GET_SCREENTEX(prim.flags) || PRIMFLAG_GET_VECTORBUF(prim.flags))
				|| (std::find(known.begin(), known.end(), prim.container) != known.end()))
			continue;
		known.push_back(prim.container);
		screens.push_back(ps5_box{ prim.bounds.x0, prim.bounds.y0, prim.bounds.x1, prim.bounds.y1 });
		good = good && (screens.back().width() >= 160) && (screens.back().height() >= 120);
	}
	return good && !screens.empty();
}


void ps5_raster::begin(render_primitive_list const &list, unsigned width, unsigned height, ps5_filter filter,
		ps5_tube tube, ps5_overlay const *bezel, render_container const *menus, ps5_overlay const *top)
{
	m_width = int(width);
	m_height = int(height);
	m_items.clear();
	unsigned pictures = 0;
	item const around{ nullptr, -1, bezel, 0, m_height };
	bool waiting = bezel && (bezel->width == m_width) && (bezel->height == m_height);
	for (render_primitive &prim : list)
	{
		if (waiting && menus && (prim.container == menus))
		{
			m_items.push_back(around);
			waiting = false;
		}
		item next{ &prim, -1, nullptr, 0, 0 };
		if (prim.type == render_primitive::LINE)
		{
			int const reach = int(prim.width * 1.5f) + 2;
			next.top = int(std::min(prim.bounds.y0, prim.bounds.y1)) - reach;
			next.bottom = int(std::max(prim.bounds.y0, prim.bounds.y1)) + reach;
		}
		else if (prim.type == render_primitive::QUAD)
		{
			next.top = nearest(prim.bounds.y0);
			next.bottom = nearest(prim.bounds.y1);
			float x = 0, y = 0;
			if (prim.texture.base)
			{
				if (m_pictures.size() <= pictures)
					m_pictures.resize(pictures + 1);
				if (prepare_picture(prim, m_pictures[pictures], filter, tube))
					next.picture = int(pictures++);
			}
			if ((next.picture < 0) && on_the_glass(prim, x, y))
			{
				prim.bounds.x0 += x;
				prim.bounds.x1 += x;
				prim.bounds.y0 += y;
				prim.bounds.y1 += y;
				next.top = nearest(prim.bounds.y0);
				next.bottom = nearest(prim.bounds.y1);
			}
		}
		else
			continue;
		m_items.push_back(next);
	}
	if (waiting)
		m_items.push_back(around);
	if (top && (top->width == m_width) && (top->height == m_height))
		m_items.push_back(item{ nullptr, -1, top, 0, m_height });
}


void ps5_raster::draw(unsigned top, unsigned bottom, std::uint32_t *rows, unsigned worker)
{
	scratch &space = m_scratch[worker];
	std::fill_n(rows, std::size_t(bottom - top) * m_width, 0U);
	for (item const &next : m_items)
	{
		if ((next.top >= int(bottom)) || (next.bottom <= int(top)))
			continue;
		if (next.overlay)
			draw_overlay(*next.overlay, int(top), int(bottom), rows);
		else if ((next.picture >= 0) && (m_pictures[next.picture].tube != ps5_tube::OFF))
			draw_tube(m_pictures[next.picture], int(top), int(bottom), rows, space);
		else if (next.picture >= 0)
			draw_picture(m_pictures[next.picture], int(top), int(bottom), rows, space);
		else if (next.prim->type == render_primitive::LINE)
			draw_line(*next.prim, int(top), int(bottom), rows);
		else if (next.prim->texture.base)
			draw_quad(*next.prim, int(top), int(bottom), rows, space);
		else
			draw_rect(*next.prim, int(top), int(bottom), rows);
	}
}

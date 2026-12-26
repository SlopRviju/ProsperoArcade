// license:BSD-3-Clause
//============================================================
//
//  ps5symbol.cpp - functions of the loaded system modules, by name
//
//============================================================

#include "ps5log.h"
#include "ps5sys.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>


//============================================================
//  NID encoding
//
//  PS5 modules key their exports by NID, a hash of the symbol
//  name, not by plain text, so sceKernelDlsym with a plain name
//  misses them.  nid_encode() is the SDK's algorithm (crt/nid.c),
//  embedded here so the title does not depend on that object:
//  SHA-1 over the name plus a fixed salt, first 8 bytes of the
//  digest byte-swapped, base64-encoded to 11 characters.
//============================================================

namespace {

struct sha1_ctx
{
	std::uint32_t state[5];
	std::uint64_t count;
	std::uint8_t buffer[64];
};

std::uint32_t sha1_rol(std::uint32_t value, int bits)
{
	return (value << bits) | (value >> (32 - bits));
}

void sha1_transform(std::uint32_t state[5], std::uint8_t const block[64])
{
	std::uint32_t w[80];
	for (int i = 0; i < 16; i++)
		w[i] = (std::uint32_t(block[i * 4]) << 24) | (std::uint32_t(block[i * 4 + 1]) << 16) |
				(std::uint32_t(block[i * 4 + 2]) << 8) | std::uint32_t(block[i * 4 + 3]);
	for (int i = 16; i < 80; i++)
		w[i] = sha1_rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

	std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
	for (int i = 0; i < 80; i++)
	{
		std::uint32_t f, k;
		if (i < 20)       { f = (b & c) | (~b & d);          k = 0x5a827999; }
		else if (i < 40)  { f = b ^ c ^ d;                   k = 0x6ed9eba1; }
		else if (i < 60)  { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
		else              { f = b ^ c ^ d;                   k = 0xca62c1d6; }
		std::uint32_t const tmp = sha1_rol(a, 5) + f + e + k + w[i];
		e = d; d = c; c = sha1_rol(b, 30); b = a; a = tmp;
	}
	state[0] += a; state[1] += b; state[2] += c; state[3] += d; state[4] += e;
}

void sha1(std::uint8_t const *data, std::size_t len, std::uint8_t digest[20])
{
	sha1_ctx ctx;
	ctx.state[0] = 0x67452301; ctx.state[1] = 0xefcdab89; ctx.state[2] = 0x98badcfe;
	ctx.state[3] = 0x10325476; ctx.state[4] = 0xc3d2e1f0;
	ctx.count = 0;

	auto const update = [&ctx] (std::uint8_t const *bytes, std::size_t count)
	{
		std::size_t index = (ctx.count >> 3) & 63;
		ctx.count += std::uint64_t(count) << 3;
		for (std::size_t i = 0; i < count; i++)
		{
			ctx.buffer[index++] = bytes[i];
			if (index == 64)
			{
				sha1_transform(ctx.state, ctx.buffer);
				index = 0;
			}
		}
	};

	update(data, len);

	std::uint8_t const pad = 0x80;
	std::uint64_t const bits = ctx.count;
	update(&pad, 1);
	std::uint8_t const zero = 0;
	while (((ctx.count >> 3) & 63) != 56)
		update(&zero, 1);
	std::uint8_t length[8];
	for (int i = 0; i < 8; i++)
		length[i] = std::uint8_t(bits >> ((7 - i) * 8));
	update(length, 8);

	for (int i = 0; i < 20; i++)
		digest[i] = std::uint8_t(ctx.state[i >> 2] >> ((3 - (i & 3)) * 8));
}

// writes the 11-character NID of [symbol] plus a terminator into [nid]
void nid_encode(char const *symbol, char nid[12])
{
	static std::uint8_t const salt[16] =
	{
		0x51, 0x8d, 0x64, 0xa6, 0x35, 0xde, 0xd8, 0xc1,
		0xe6, 0xb0, 0x39, 0xb1, 0xc3, 0xe5, 0x52, 0x30
	};
	static char const charset[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";

	std::vector<std::uint8_t> message(symbol, symbol + std::strlen(symbol));
	message.insert(message.end(), std::begin(salt), std::end(salt));

	std::uint8_t digest[20];
	sha1(message.data(), message.size(), digest);

	std::uint8_t bytes[9] = { 0 };
	for (int i = 0; i < 8; i++)
		bytes[i] = digest[7 - i];

	for (int i = 0, j = 0; j < 11;)
	{
		std::uint32_t const abc = (std::uint32_t(bytes[i]) << 16) | (std::uint32_t(bytes[i + 1]) << 8) | bytes[i + 2];
		i += 3;
		nid[j++] = charset[(abc >> 18) & 0x3f];
		nid[j++] = charset[(abc >> 12) & 0x3f];
		nid[j++] = charset[(abc >> 6) & 0x3f];
		nid[j++] = charset[abc & 0x3f];
	}
	nid[11] = 0;
}

} // anonymous namespace


//============================================================
//  ps5_find_loaded_symbol - a function of any loaded module
//
//  For the libraries a title gets no working imports from
//  (they are not loaded for it, or only after the fact).  PS5
//  exports are keyed by NID, so the plain name is tried first
//  and the NID-encoded name second.
//============================================================

void *ps5_find_loaded_symbol(char const *name)
{
	int handles[256];
	std::size_t count = 0;
	if (sceKernelGetModuleList(handles, std::size(handles), &count))
		return nullptr;
	count = std::min(count, std::size(handles));

	char nid[12];
	nid_encode(name, nid);

	for (char const *symbol : { name, static_cast<char const *>(nid) })
	{
		for (std::size_t i = 0; i < count; i++)
		{
			void *address = nullptr;
			if (!sceKernelDlsym(handles[i], symbol, &address) && address)
				return address;
		}
	}
	return nullptr;
}

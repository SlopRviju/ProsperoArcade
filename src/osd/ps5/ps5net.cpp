// license:BSD-3-Clause
//============================================================
//
//  ps5net.cpp - a small HTTPS client for the frontend
//
//  Mbed TLS over the kernel's own sockets.  The system's HTTP
//  and TLS libraries are not used: a title that declares an
//  old SDK is refused some of them, and which ones depends on
//  the firmware (see the on-screen keyboard, ps5text.cpp).
//
//  One request per connection, GET only, no redirects.  Meant
//  for a single thread.
//
//============================================================

#include "ps5net.h"

#if __has_include("mbedtls/ssl.h")

#include "ps5ca.h"

#if defined(__PROSPERO__)
#include "ps5log.h"
#endif

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

// defined below, called by Mbed TLS
extern "C" int mbedtls_hardware_poll(void *data, unsigned char *output, std::size_t length, std::size_t *written);

#include <immintrin.h>

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>

#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>


namespace {

using clock_type = std::chrono::steady_clock;

constexpr auto CONNECT_TIME = std::chrono::seconds(10);
constexpr auto SILENCE_TIME = std::chrono::seconds(15);      // without a byte moving
constexpr auto TOTAL_TIME = std::chrono::seconds(90);


// A title is given some of the kernel's POSIX calls as null pointers, so each
// is looked up among the loaded modules and checked before anything is sent.
struct socket_calls
{
	decltype(&::socket) socket = &::socket;
	decltype(&::connect) connect = &::connect;
	decltype(&::fcntl) fcntl = &::fcntl;
	decltype(&::poll) poll = &::poll;
	decltype(&::send) send = &::send;
	decltype(&::recv) recv = &::recv;
	decltype(&::setsockopt) setsockopt = &::setsockopt;
	decltype(&::getsockopt) getsockopt = &::getsockopt;
	decltype(&::close) close = &::close;
	char const *missing = nullptr;

	socket_calls()
	{
		find("socket", socket);
		find("connect", connect);
		find("fcntl", fcntl);
		find("poll", poll);
		find("send", send);
		find("recv", recv);
		find("setsockopt", setsockopt);
		find("getsockopt", getsockopt);
		find("close", close);
	}

private:
	template <typename T>
	void find(char const *name, T &call)
	{
#if defined(__PROSPERO__)
		if (void *const address = ps5_find_loaded_symbol(name))
			call = reinterpret_cast<T>(address);
#endif
		T volatile const checked = call;    // the compiler takes functions for never null
		if (!checked)
			missing = name;
	}
};

socket_calls const &net()
{
	static socket_calls const calls;
	return calls;
}


struct connection
{
	explicit connection(std::atomic<bool> const &stopper) : stop(stopper), last(clock_type::now()), start(last) { }
	~connection()
	{
		if (fd >= 0)
			net().close(fd);
	}
	connection(connection const &) = delete;

	// waits for the socket in short steps, so that [stop] is noticed
	bool wait(short events, clock_type::time_point until)
	{
		while (!stop)
		{
			auto const now = clock_type::now();
			if (now >= until)
				return false;
			struct pollfd entry = { fd, events, 0 };
			int const ready = net().poll(&entry, 1, 100);
			if (ready > 0)
				return true;
			if ((ready < 0) && (errno != EINTR))
				return false;
		}
		return false;
	}

	bool wait_quietly(short events) { return wait(events, std::min(last + SILENCE_TIME, start + TOTAL_TIME)); }

	std::atomic<bool> const &stop;
	clock_type::time_point last;
	clock_type::time_point const start;
	int fd = -1;
};


//============================================================
//  names to addresses
//============================================================

bool connect_to(connection &link, std::uint32_t address, std::uint16_t port, std::string &error)
{
	link.fd = net().socket(AF_INET, SOCK_STREAM, 0);
	if (link.fd < 0)
	{
		error = "socket: errno " + std::to_string(errno);
		return false;
	}
	net().fcntl(link.fd, F_SETFL, net().fcntl(link.fd, F_GETFL, 0) | O_NONBLOCK);
#if defined(SO_NOSIGPIPE)
	int const on = 1;
	net().setsockopt(link.fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif

	struct sockaddr_in to;
	std::memset(&to, 0, sizeof(to));
#if defined(__FreeBSD__) || defined(__PROSPERO__)
	to.sin_len = sizeof(to);
#endif
	to.sin_family = AF_INET;
	to.sin_port = htons(port);
	to.sin_addr.s_addr = address;
	if (net().connect(link.fd, reinterpret_cast<struct sockaddr *>(&to), sizeof(to)))
	{
		if (errno != EINPROGRESS)
		{
			error = "connect: errno " + std::to_string(errno);
			return false;
		}
		int problem = 0;
		socklen_t size = sizeof(problem);
		if (!link.wait(POLLOUT, clock_type::now() + CONNECT_TIME))
		{
			error = "no answer from the server";
			return false;
		}
		if (net().getsockopt(link.fd, SOL_SOCKET, SO_ERROR, &problem, &size) || problem)
		{
			error = "connect: errno " + std::to_string(problem);
			return false;
		}
	}
	link.last = clock_type::now();
	return true;
}


#if defined(__PROSPERO__)

// the console's own resolver, when its library happens to be loaded
bool system_lookup(std::string const &host, std::uint32_t &address)
{
	using pool_create = int (*)(char const *, int, int);
	using resolver_create = int (*)(char const *, int, int);
	using resolver_start = int (*)(int, char const *, struct in_addr *, int, int, int);
	using destroy = int (*)(int);
	auto const make_pool = reinterpret_cast<pool_create>(ps5_find_loaded_symbol("sceNetPoolCreate"));
	auto const drop_pool = reinterpret_cast<destroy>(ps5_find_loaded_symbol("sceNetPoolDestroy"));
	auto const make = reinterpret_cast<resolver_create>(ps5_find_loaded_symbol("sceNetResolverCreate"));
	auto const drop = reinterpret_cast<destroy>(ps5_find_loaded_symbol("sceNetResolverDestroy"));
	auto const start = reinterpret_cast<resolver_start>(ps5_find_loaded_symbol("sceNetResolverStartNtoa"));
	if (!make_pool || !drop_pool || !make || !drop || !start)
		return false;

	int const pool = make_pool("mame resolver", 16384, 0);
	if (pool < 0)
		return false;
	bool found = false;
	int const resolver = make("mame resolver", pool, 0);
	if (resolver >= 0)
	{
		struct in_addr result;
		std::memset(&result, 0, sizeof(result));
		found = !start(resolver, host.c_str(), &result, 5000000, 2, 0) && result.s_addr;
		address = result.s_addr;
		drop(resolver);
	}
	drop_pool(pool);
	return found;
}

#else

bool system_lookup(std::string const &, std::uint32_t &) { return false; }

#endif


// steps over a name in a DNS message; 0 when it runs off the end
std::size_t skip_name(unsigned char const *message, std::size_t size, std::size_t at)
{
	while (at < size)
	{
		unsigned const length = message[at];
		if (!length)
			return at + 1;
		if ((length & 0xc0) == 0xc0)
			return (at + 2 <= size) ? (at + 2) : 0;
		at += length + 1;
	}
	return 0;
}


// a question for the address of [host], straight to a public name server
bool ask_server(connection &link, std::uint32_t server, std::string const &host, std::uint32_t &address)
{
	unsigned char random[2];
	std::size_t got = 0;
	if (mbedtls_hardware_poll(nullptr, random, sizeof(random), &got) || (got != sizeof(random)))
		return false;

	std::string question(12, '\0');
	question[0] = char(random[0]);
	question[1] = char(random[1]);
	question[2] = 1;                    // please recurse
	question[5] = 1;                    // one question
	for (std::size_t begin = 0; begin < host.size(); )
	{
		std::size_t const end = std::min(host.find('.', begin), host.size());
		question.push_back(char(end - begin));
		question.append(host, begin, end - begin);
		begin = end + 1;
	}
	question.append(std::string("\0\0\1\0\1", 5));

	link.fd = net().socket(AF_INET, SOCK_DGRAM, 0);
	if (link.fd < 0)
		return false;
	struct sockaddr_in to;
	std::memset(&to, 0, sizeof(to));
#if defined(__FreeBSD__) || defined(__PROSPERO__)
	to.sin_len = sizeof(to);
#endif
	to.sin_family = AF_INET;
	to.sin_port = htons(53);
	to.sin_addr.s_addr = server;
	// connected, so that only this server's answers come in
	if (net().connect(link.fd, reinterpret_cast<struct sockaddr *>(&to), sizeof(to)) || (net().send(link.fd, question.data(), question.size(), 0) < 0))
		return false;
	if (!link.wait(POLLIN, clock_type::now() + std::chrono::seconds(3)))
		return false;

	unsigned char message[1500];
	ssize_t const size = net().recv(link.fd, message, sizeof(message), 0);
	if ((size < 12) || (message[0] != random[0]) || (message[1] != random[1]) || (message[3] & 0x0f))
		return false;
	std::size_t at = 12;
	for (unsigned i = (message[4] << 8) | message[5]; i; i--)
		if (!(at = skip_name(message, size, at)) || ((at += 4) > std::size_t(size)))
			return false;
	for (unsigned i = (message[6] << 8) | message[7]; i; i--)
	{
		if (!(at = skip_name(message, size, at)) || (at + 10 > std::size_t(size)))
			return false;
		unsigned const type = (message[at] << 8) | message[at + 1], length = (message[at + 8] << 8) | message[at + 9];
		at += 10;
		if (at + length > std::size_t(size))
			return false;
		if ((type == 1) && (length == 4))
		{
			std::memcpy(&address, &message[at], 4);
			return true;
		}
		at += length;
	}
	return false;
}


bool lookup(std::atomic<bool> const &stop, std::string const &host, std::uint32_t &address)
{
	if (system_lookup(host, address))
		return true;
	for (std::uint32_t const server : { 0x01010101U, 0x08080808U, 0x01010101U, 0x08080808U })
	{
		connection link(stop);
		if (ask_server(link, server, host, address))
			return true;
		if (stop)
			break;
	}
	return false;
}


//============================================================
//  TLS
//============================================================

int tls_send(void *context, unsigned char const *data, std::size_t size)
{
	connection &link = *static_cast<connection *>(context);
#if defined(MSG_NOSIGNAL)
	ssize_t const count = net().send(link.fd, data, size, MSG_NOSIGNAL);
#else
	ssize_t const count = net().send(link.fd, data, size, 0);
#endif
	if (count >= 0)
	{
		link.last = clock_type::now();
		return int(count);
	}
	return ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR)) ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

int tls_receive(void *context, unsigned char *data, std::size_t size)
{
	connection &link = *static_cast<connection *>(context);
	ssize_t const count = net().recv(link.fd, data, size, 0);
	if (count > 0)
		link.last = clock_type::now();
	if (count >= 0)
		return int(count);
	return ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR)) ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_CONN_EOF;
}


std::string describe(char const *what, int code)
{
	char text[128];
	mbedtls_strerror(code, text, sizeof(text));
	return std::string(what) + ": " + text;
}


// what every connection shares: random numbers and the trusted authorities
struct tls_setup
{
	tls_setup()
	{
		mbedtls_entropy_init(&entropy);
		mbedtls_ctr_drbg_init(&random);
		mbedtls_x509_crt_init(&authorities);
		mbedtls_ssl_config_init(&config);

		int result = int(psa_crypto_init());
		if (result)
			problem = "psa_crypto_init: " + std::to_string(result);
		else if ((result = mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0)))
			problem = describe("random numbers", result);
		else if ((result = mbedtls_x509_crt_parse(&authorities, reinterpret_cast<unsigned char const *>(TRUSTED_AUTHORITIES), sizeof(TRUSTED_AUTHORITIES))))
			problem = describe("authorities", result);
		else if ((result = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)))
			problem = describe("configuration", result);
		if (!problem.empty())
			return;
		mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
		mbedtls_ssl_conf_ca_chain(&config, &authorities, nullptr);
		mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
	}

	mbedtls_entropy_context entropy;
	mbedtls_ctr_drbg_context random;
	mbedtls_x509_crt authorities;
	mbedtls_ssl_config config;
	std::string problem;
};


struct tls_session
{
	tls_session() { mbedtls_ssl_init(&ssl); }
	~tls_session() { mbedtls_ssl_free(&ssl); }
	mbedtls_ssl_context ssl;
};


// whether an operation that returned [result] is worth repeating
bool again(connection &link, int result)
{
	switch (result)
	{
	case MBEDTLS_ERR_SSL_WANT_READ:                     return link.wait_quietly(POLLIN);
	case MBEDTLS_ERR_SSL_WANT_WRITE:                    return link.wait_quietly(POLLOUT);
	case MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET:   return true;
	default:                                            return false;
	}
}


//============================================================
//  HTTP
//============================================================

std::string header(std::string const &head, char const *name)
{
	std::size_t const length = std::strlen(name);
	for (std::size_t line = head.find("\r\n"); line != std::string::npos; line = head.find("\r\n", line + 2))
	{
		std::size_t const at = line + 2;
		if ((head.size() <= at + length) || (head[at + length] != ':'))
			continue;
		bool same = true;
		for (std::size_t i = 0; same && (i < length); i++)
			same = std::tolower(static_cast<unsigned char>(head[at + i])) == name[i];
		if (!same)
			continue;
		std::size_t const begin = head.find_first_not_of(" \t", at + length + 1);
		std::size_t const end = head.find("\r\n", at);
		return (begin < end) ? head.substr(begin, end - begin) : std::string();
	}
	return std::string();
}


// joins the pieces of a chunked body; false if it is cut short
bool join_chunks(std::string const &body, std::string &data)
{
	for (std::size_t at = 0; ; )
	{
		std::size_t const line = body.find("\r\n", at);
		if (line == std::string::npos)
			return false;
		char *end = nullptr;
		unsigned long long const size = std::strtoull(body.c_str() + at, &end, 16);
		if (end == body.c_str() + at)
			return false;
		if (!size)
			return true;
		if ((size > body.size()) || (line + 2 + size + 2 > body.size()))
			return false;
		data.append(body, line + 2, size);
		at = line + 2 + size + 2;
	}
}

} // anonymous namespace


// Mbed TLS asks this for every seed it needs (MBEDTLS_ENTROPY_HARDWARE_ALT)
extern "C" __attribute__((target("rdrnd")))
int mbedtls_hardware_poll(void *, unsigned char *output, std::size_t length, std::size_t *written)
{
	*written = 0;

	std::size_t from_kernel = 0;
	if (std::FILE *const file = std::fopen("/dev/urandom", "rb"))
	{
		std::setvbuf(file, nullptr, _IONBF, 0);
		from_kernel = std::fread(output, 1, length, file);
		std::fclose(file);
	}
	bool const kernel = from_kernel == length;
	if (!kernel)
		std::memset(output, 0, length);

	// the processor's generator on top, or alone
	bool processor = true;
	unsigned long long previous = 0;
	for (std::size_t at = 0; processor && (at < length); at += sizeof(previous))
	{
		unsigned long long value = 0;
		int good = 0;
		for (int tries = 0; !good && (tries < 16); tries++)
			good = _rdrand64_step(&value) && value && (value != ~0ULL) && (value != previous);
		processor = good;
		previous = value;
		for (std::size_t i = 0; processor && (i < sizeof(value)) && (at + i < length); i++)
			output[at + i] ^= static_cast<unsigned char>(value >> (i * 8));
	}
	if (!kernel && !processor)
		return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
	*written = length;
	return 0;
}


bool ps5_https_get(
		std::string const &url,
		std::size_t limit,
		std::atomic<bool> const &stop,
		int &status,
		std::string &data,
		std::string &error)
{
	status = 0;
	data.clear();

	constexpr std::size_t SCHEME = 8;
	if (url.compare(0, SCHEME, "https://") || (url.find_first_of(" \r\n") != std::string::npos))
	{
		error = "not an address that can be asked";
		return false;
	}
	std::size_t const slash = std::min(url.find('/', SCHEME), url.size());
	std::string const host = url.substr(SCHEME, slash - SCHEME);
	std::string const path = (slash < url.size()) ? url.substr(slash) : std::string("/");

	if (net().missing)
	{
		error = std::string("no ") + net().missing + " for this title";
		return false;
	}
	static tls_setup setup;
	if (!setup.problem.empty())
	{
		error = setup.problem;
		return false;
	}

	std::uint32_t address = 0;
	if (!lookup(stop, host, address))
	{
		error = "cannot find " + host;
		return false;
	}
	connection link(stop);
	if (!connect_to(link, address, 443, error))
		return false;

	tls_session session;
	int result = mbedtls_ssl_setup(&session.ssl, &setup.config);
	if (!result)
		result = mbedtls_ssl_set_hostname(&session.ssl, host.c_str());
	if (result)
	{
		error = describe("setup", result);
		return false;
	}
	mbedtls_ssl_set_bio(&session.ssl, &link, tls_send, tls_receive, nullptr);
	while ((result = mbedtls_ssl_handshake(&session.ssl)))
	{
		if (again(link, result))
			continue;
		error = describe("handshake", result);
		std::uint32_t const doubts = mbedtls_ssl_get_verify_result(&session.ssl);
		if (doubts && (doubts != 0xffffffffU))
		{
			char text[256] = "";
			mbedtls_x509_crt_verify_info(text, sizeof(text), " ", doubts);
			error.append(text);
		}
		return false;
	}

	std::string const request = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUser-Agent: ProsperoArcade/0.289\r\nAccept: */*\r\nConnection: close\r\n\r\n";
	for (std::size_t sent = 0; sent < request.size(); )
	{
		result = mbedtls_ssl_write(&session.ssl, reinterpret_cast<unsigned char const *>(request.data()) + sent, request.size() - sent);
		if (result > 0)
			sent += result;
		else if (!again(link, result))
		{
			error = describe("sending", result);
			return false;
		}
	}

	std::string answer;
	std::size_t body = std::string::npos;
	unsigned long long expected = ~0ULL;
	bool chunked = false;
	for (;;)
	{
		unsigned char buffer[16384];
		result = mbedtls_ssl_read(&session.ssl, buffer, sizeof(buffer));
		if (result > 0)
		{
			answer.append(reinterpret_cast<char const *>(buffer), result);
			if (body == std::string::npos)
			{
				std::size_t const end = answer.find("\r\n\r\n");
				if (end != std::string::npos)
				{
					body = end + 4;
					std::string const head = answer.substr(0, end + 2);
					std::string const length = header(head, "content-length");
					chunked = header(head, "transfer-encoding").find("chunked") != std::string::npos;
					if (!chunked && !length.empty())
						expected = std::strtoull(length.c_str(), nullptr, 10);
				}
			}
			if (answer.size() > limit + 65536)
			{
				error = "the answer is too long";
				return false;
			}
			if ((body != std::string::npos) && (answer.size() - body >= expected))
				break;
		}
		else if (!result || (result == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) || (result == MBEDTLS_ERR_SSL_CONN_EOF))
			break;
		else if (!again(link, result))
		{
			error = describe("receiving", result);
			return false;
		}
	}
	if (stop)
		return false;

	if ((body == std::string::npos) || answer.compare(0, 7, "HTTP/1.") || (answer.size() < 12))
	{
		error = "not an HTTP answer";
		return false;
	}
	std::string content = answer.substr(body);
	if (chunked)
	{
		if (!join_chunks(content, data))
		{
			error = "the answer was cut short";
			return false;
		}
	}
	else
	{
		if ((expected != ~0ULL) && (content.size() < expected))
		{
			error = "the answer was cut short";
			return false;
		}
		data = std::move(content);
	}
	status = std::atoi(answer.c_str() + 9);
	return true;
}


bool ps5_local_request(std::uint16_t port, std::string const &data, std::string *answer, std::string &error)
{
	if (net().missing)
	{
		error = std::string("no ") + net().missing + " for this title";
		return false;
	}
	std::atomic<bool> const never(false);
	connection link(never);
	if (!connect_to(link, htonl(INADDR_LOOPBACK), port, error))
		return false;
	for (std::size_t sent = 0; sent < data.size(); )
	{
		ssize_t const count = net().send(link.fd, data.data() + sent, data.size() - sent, 0);
		if (count > 0)
		{
			sent += std::size_t(count);
			link.last = clock_type::now();
		}
		else if ((count < 0) && (errno == EINTR))
			continue;
		else if ((count < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK)) && link.wait_quietly(POLLOUT))
			continue;
		else
		{
			error = "send: errno " + std::to_string(errno);
			return false;
		}
	}
	if (!answer)
		return true;
	answer->clear();
	while (link.wait_quietly(POLLIN))
	{
		char buffer[4096];
		ssize_t const count = net().recv(link.fd, buffer, sizeof(buffer), 0);
		if (count > 0)
		{
			answer->append(buffer, std::size_t(count));
			link.last = clock_type::now();
		}
		else if (!count)
			return true;
		else if ((errno != EINTR) && (errno != EAGAIN) && (errno != EWOULDBLOCK))
			break;
	}
	error = "the answer was cut short";
	return false;
}

#else // no Mbed TLS

bool ps5_https_get(std::string const &, std::size_t, std::atomic<bool> const &, int &status, std::string &, std::string &error)
{
	status = 0;
	error = "built without Mbed TLS";
	return false;
}

bool ps5_local_request(std::uint16_t, std::string const &, std::string *, std::string &error)
{
	error = "built without Mbed TLS";
	return false;
}

#endif

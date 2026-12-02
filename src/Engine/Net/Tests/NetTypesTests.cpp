#include <cstring>

#include "Engine/Net/Core/NetTypes.h"
#include "doctest.h"

using namespace Struktur::Net;

TEST_CASE("TickBefore orders ticks across a wrap of the counter")
{
	CHECK(TickBefore(10, 11));
	CHECK_FALSE(TickBefore(11, 10));
	CHECK_FALSE(TickBefore(10, 10));
	// 5 ticks before the wrap is earlier than 5 ticks after it.
	const Tick beforeWrap = 0xFFFFFFFBu;
	const Tick afterWrap  = 4;
	CHECK(TickBefore(beforeWrap, afterWrap));
	CHECK_FALSE(TickBefore(afterWrap, beforeWrap));
}

TEST_CASE("The net tick is 20 Hz")
{
	CHECK(NET_TICK_HZ == 20);
	CHECK(NET_TICK_SECONDS == doctest::Approx(0.05));
}

TEST_CASE("Ids reserve one invalid value")
{
	CHECK(static_cast<uint32_t>(NetId::INVALID) == 0);
	CHECK(static_cast<uint16_t>(ClientId::SERVER) == 0);
	CHECK(ClientId::SERVER != ClientId::INVALID);
}

TEST_CASE("Each net mode answers the three questions game code asks")
{
	// Standalone: authority and a player, no transport.
	CHECK(HasAuthority(NetMode::STANDALONE));
	CHECK(HasLocalPlayer(NetMode::STANDALONE));
	CHECK_FALSE(UsesTransport(NetMode::STANDALONE));

	// A listen server is the authority and a player, over a transport.
	CHECK(HasAuthority(NetMode::LISTEN_SERVER));
	CHECK(HasLocalPlayer(NetMode::LISTEN_SERVER));
	CHECK(UsesTransport(NetMode::LISTEN_SERVER));

	// A dedicated server is the authority with no player.
	CHECK(HasAuthority(NetMode::DEDICATED_SERVER));
	CHECK_FALSE(HasLocalPlayer(NetMode::DEDICATED_SERVER));
	CHECK(UsesTransport(NetMode::DEDICATED_SERVER));

	// A client has a player and no authority.
	CHECK_FALSE(HasAuthority(NetMode::CLIENT));
	CHECK(HasLocalPlayer(NetMode::CLIENT));
	CHECK(UsesTransport(NetMode::CLIENT));
}

TEST_CASE("Net modes have names")
{
	CHECK(std::strcmp(ToString(NetMode::STANDALONE), "Standalone") == 0);
	CHECK(std::strcmp(ToString(NetMode::LISTEN_SERVER), "ListenServer") == 0);
	CHECK(std::strcmp(ToString(NetMode::DEDICATED_SERVER), "DedicatedServer") == 0);
	CHECK(std::strcmp(ToString(NetMode::CLIENT), "Client") == 0);
	CHECK(std::strcmp(ToString(static_cast<NetMode>(200)), "Unknown") == 0);
}

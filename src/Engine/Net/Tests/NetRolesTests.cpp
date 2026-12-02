#include "Engine/Net/Core/NetRoles.h"
#include "doctest.h"

using namespace Struktur::Net;

// Existing systems are LOCAL_PLAYER: they run everywhere a player sits, and never on a dedicated server.
static_assert(RunsIn(SystemRole::LOCAL_PLAYER, NetMode::STANDALONE));
static_assert(RunsIn(SystemRole::LOCAL_PLAYER, NetMode::LISTEN_SERVER));
static_assert(RunsIn(SystemRole::LOCAL_PLAYER, NetMode::CLIENT));
static_assert(!RunsIn(SystemRole::LOCAL_PLAYER, NetMode::DEDICATED_SERVER));

// Authority systems run wherever the machine is the authority, and never on a client.
static_assert(RunsIn(SystemRole::AUTHORITY, NetMode::STANDALONE));
static_assert(RunsIn(SystemRole::AUTHORITY, NetMode::LISTEN_SERVER));
static_assert(RunsIn(SystemRole::AUTHORITY, NetMode::DEDICATED_SERVER));
static_assert(!RunsIn(SystemRole::AUTHORITY, NetMode::CLIENT));

// A system for both roles (the simulation step) runs in every mode.
static_assert(RunsIn(SystemRole::AUTHORITY | SystemRole::LOCAL_PLAYER, NetMode::STANDALONE));
static_assert(RunsIn(SystemRole::AUTHORITY | SystemRole::LOCAL_PLAYER, NetMode::LISTEN_SERVER));
static_assert(RunsIn(SystemRole::AUTHORITY | SystemRole::LOCAL_PLAYER, NetMode::DEDICATED_SERVER));
static_assert(RunsIn(SystemRole::AUTHORITY | SystemRole::LOCAL_PLAYER, NetMode::CLIENT));

// A system with no roles never runs.
static_assert(!RunsIn(SystemRoles{}, NetMode::STANDALONE));

TEST_CASE("Roles combine and report what they hold")
{
	const SystemRoles both = SystemRole::AUTHORITY | SystemRole::LOCAL_PLAYER;
	CHECK(both.Has(SystemRole::AUTHORITY));
	CHECK(both.Has(SystemRole::LOCAL_PLAYER));
	const SystemRoles authority = SystemRole::AUTHORITY;
	CHECK(authority.Has(SystemRole::AUTHORITY));
	CHECK_FALSE(authority.Has(SystemRole::LOCAL_PLAYER));
	CHECK_FALSE(SystemRoles{}.Has(SystemRole::AUTHORITY));
}

TEST_CASE("Systems run in the modes their roles serve")
{
	// The same facts as the compile-time checks, once more at run time so a failure names the mode.
	CHECK(RunsIn(SystemRole::LOCAL_PLAYER, NetMode::CLIENT));
	CHECK_FALSE(RunsIn(SystemRole::LOCAL_PLAYER, NetMode::DEDICATED_SERVER));
	CHECK_FALSE(RunsIn(SystemRole::AUTHORITY, NetMode::CLIENT));
	CHECK(RunsIn(SystemRole::AUTHORITY, NetMode::LISTEN_SERVER));
}

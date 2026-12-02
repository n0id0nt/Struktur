#pragma once

#include <cstdint>

namespace Struktur::Net
{
// Server-assigned identity of a net entity. Only this crosses machines - never an entt::entity, an index or a pointer.
// 0 is never assigned.
enum class NetId : uint32_t
{
	INVALID = 0,
};

// A connection as the authority numbers it. The authority itself is 0 (the owner of entities no player controls, such
// as AI riders).
enum class ClientId : uint16_t
{
	SERVER  = 0,
	INVALID = 0xFFFF,
};

// One step of the net simulation (NET_TICK_HZ). Wraps after about 6.8 years at 20 Hz, so compare with TickBefore().
using Tick = uint32_t;

// Microseconds on the authority's clock. Every machine estimates it from its own clock (see docs/networking).
using ServerMicros = int64_t;

// Identifies one request from one client. Retries reuse it, so the authority can recognise a request it has already
// answered.
struct RequestId
{
	ClientId client   = ClientId::INVALID;
	uint32_t sequence = 0;

	bool operator==(const RequestId&) const = default;
};

// Client-generated key for a predicted change. The confirmed change that carries the same key is the same moment, so
// its effects are not applied twice.
struct PredictionKey
{
	ClientId client   = ClientId::INVALID;
	uint32_t sequence = 0;

	bool IsValid() const
	{
		return client != ClientId::INVALID;
	}
	bool operator==(const PredictionKey&) const = default;
};

// The net simulation rate, separate from the engine's fixed step (GameData::timeStep, 60 Hz).
inline constexpr uint32_t NET_TICK_HZ    = 20;
inline constexpr double NET_TICK_SECONDS = 1.0 / static_cast<double>(NET_TICK_HZ);

// True when `first` is earlier than `second`, correct across a wrap of the tick counter.
inline constexpr bool TickBefore(Tick first, Tick second)
{
	return static_cast<int32_t>(first - second) < 0;
}

// How this process takes part. Game code asks HasAuthority() (or whether an actor is owned here), never which mode it
// is running in.
//   STANDALONE        single player: authority and owner on one machine, no transport; requests are confirmed in the
//                     frame they are made
//   LISTEN_SERVER     a player hosts: authority and owner, plus a transport to the other players
//   DEDICATED_SERVER  a headless authority, with no local player
//   CLIENT            a player connected to a host: owns its own actors, has no authority
enum class NetMode : uint8_t
{
	STANDALONE,
	LISTEN_SERVER,
	DEDICATED_SERVER,
	CLIENT,
};

inline constexpr bool HasAuthority(NetMode mode)
{
	return mode != NetMode::CLIENT;
}

inline constexpr bool HasLocalPlayer(NetMode mode)
{
	return mode != NetMode::DEDICATED_SERVER;
}

inline constexpr bool UsesTransport(NetMode mode)
{
	return mode != NetMode::STANDALONE;
}

const char* ToString(NetMode mode);
}  // namespace Struktur::Net

#pragma once

#include <cstdint>

#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Net
{
// Where a system runs. A system declares the roles it serves; a machine runs it when its net mode has one of them.
//   AUTHORITY     runs where the machine has authority (game modes, AI, request validation, the simulation of every
//                 actor)
//   LOCAL_PLAYER  runs where a player sits at the machine (input, prediction, presentation, audio, the UI)
// Both roles together serve a system the simulation and the player's machine share. Existing systems are LOCAL_PLAYER,
// so a dedicated server never registers them and nothing else changes.
enum class SystemRole : uint8_t
{
	AUTHORITY    = 1 << 0,
	LOCAL_PLAYER = 1 << 1,
};

struct SystemRoles
{
	uint8_t bits = 0;

	constexpr SystemRoles() = default;
	constexpr SystemRoles(SystemRole role) : bits(static_cast<uint8_t>(role)) {}

	constexpr SystemRoles operator|(SystemRoles other) const
	{
		SystemRoles combined;
		combined.bits = static_cast<uint8_t>(bits | other.bits);
		return combined;
	}
	constexpr bool Has(SystemRole role) const
	{
		return (bits & static_cast<uint8_t>(role)) != 0;
	}
};

constexpr SystemRoles operator|(SystemRole first, SystemRole second)
{
	return SystemRoles(first) | SystemRoles(second);
}

// Whether a machine in `mode` runs a system with these roles.
constexpr bool RunsIn(SystemRoles roles, NetMode mode)
{
	return (roles.Has(SystemRole::AUTHORITY) && HasAuthority(mode)) ||
	       (roles.Has(SystemRole::LOCAL_PLAYER) && HasLocalPlayer(mode));
}
}  // namespace Struktur::Net

#pragma once

#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Gameplay
{
// Who drives an actor.
enum class ControlledBy : uint8_t
{
	PLAYER,  // the owner's machine runs the behaviour, and the authority validates what it asks for
	AI,      // the authority runs the behaviour
};

// Whether this machine runs an actor's behaviour: an AI's runs on the authority, a player's on the machine that owns
// the actor (which is the authority in Standalone and on a listen server's own rider).
inline constexpr bool RunsBehaviour(Net::NetMode mode, ControlledBy control, bool ownedHere)
{
	return control == ControlledBy::AI ? Net::HasAuthority(mode) : ownedHere;
}

const char* ToString(ControlledBy control);
}  // namespace Struktur::Gameplay

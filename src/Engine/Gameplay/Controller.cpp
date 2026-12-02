#include "Controller.h"

namespace Struktur::Gameplay
{
using Net::NetMode;

// Who runs which behaviour, for every mode. These are facts about the design, so they are checked when it compiles.
static_assert(RunsBehaviour(NetMode::STANDALONE, ControlledBy::PLAYER, true));
static_assert(RunsBehaviour(NetMode::STANDALONE, ControlledBy::AI, false));
static_assert(RunsBehaviour(NetMode::LISTEN_SERVER, ControlledBy::AI, false));
static_assert(RunsBehaviour(NetMode::LISTEN_SERVER, ControlledBy::PLAYER, true));
static_assert(!RunsBehaviour(NetMode::LISTEN_SERVER, ControlledBy::PLAYER, false), "another player's rider");
static_assert(RunsBehaviour(NetMode::DEDICATED_SERVER, ControlledBy::AI, false));
static_assert(!RunsBehaviour(NetMode::DEDICATED_SERVER, ControlledBy::PLAYER, false), "it owns no player's rider");
static_assert(RunsBehaviour(NetMode::CLIENT, ControlledBy::PLAYER, true));
static_assert(!RunsBehaviour(NetMode::CLIENT, ControlledBy::AI, false), "a client never runs an AI");
static_assert(!RunsBehaviour(NetMode::CLIENT, ControlledBy::PLAYER, false));

const char* ToString(ControlledBy control)
{
	switch (control)
	{
		case ControlledBy::PLAYER:
			return "Player";
		case ControlledBy::AI:
			return "AI";
	}
	return "Unknown";
}
}  // namespace Struktur::Gameplay

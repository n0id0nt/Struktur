#pragma once

#include "Engine/Gameplay/Controller.h"
#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Gameplay
{
// Who drives an actor. Which controller an actor has is state, changed by a request: that is how a rider whose player
// disconnected is handed to an AI controller.
struct Controller
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	ControlledBy by = ControlledBy::PLAYER;

	bool operator==(const Controller&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(by);
	}
};

// The behaviour an actor's controller is running. Chosen by the behaviour selector, on the authority only.
struct ActiveBehaviour
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	BehaviourId id = BehaviourId::NONE;

	bool operator==(const ActiveBehaviour&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(id);
	}
};
// Which selector chooses this actor's behaviour. An actor without one keeps the behaviour it was given.
struct BehaviourSelector
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	SelectorId id = SelectorId::NONE;

	bool operator==(const BehaviourSelector&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(id);
	}
};

// Something this actor's selector may care about changed, and it has not been asked since (Selector.h). The
// authority's own bookkeeping: a machine that becomes the authority marks every actor.
struct SelectionNeeded
{
};

// A game mode's phase, on the entity that stands for the event (a race, a workout, a free ride). The mode itself is the
// behaviour that entity runs: it decides on the authority which phase the event is in, with a SetPhase request, and
// everyone sees the phase as state. Which numbers mean which phase is the mode's own.
struct GameModeState
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	uint16_t phase                   = 0;  // 0: not decided yet
	Net::ServerMicros phaseStartedAt = 0;

	bool operator==(const GameModeState&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(phase);
		stream.Value(phaseStartedAt);
	}
};
}  // namespace Struktur::Gameplay

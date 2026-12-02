#pragma once

#include "Engine/Gameplay/Controller.h"
#include "Engine/Gameplay/GameplayTypes.h"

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
}  // namespace Struktur::Gameplay

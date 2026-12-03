#pragma once

// The requests every game's gameplay framework makes (ids 1-99 are reserved for the engine; a game starts at 100), and
// the rules that apply them. See docs/networking/adr/0004 and 0014.

#include <cstdint>

#include "Engine/Gameplay/Ability.h"
#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Net/Core/NetKnowledge.h"
#include "Engine/Net/Core/NetRequests.h"
#include "Engine/Net/Core/NetState.h"
#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Gameplay
{
// A behaviour (or a game mode) asks for an actor to play an ability. Predicted by the owner for a player's actor, applied
// at once on the authority for an AI's and for everyone in single player.
struct ActivateAbility
{
	static constexpr uint16_t TYPE_ID                   = 1;
	static constexpr Net::RequestCategory CATEGORY      = Net::RequestCategory::GAMEPLAY;
	static constexpr uint16_t PER_MINUTE                = 120;
	Net::NetId actor                                    = Net::NetId::INVALID;
	AbilityId ability                                   = AbilityId::NONE;
	uint16_t parameter                                  = 0;
	Net::ServerMicros startAt                           = 0;  // the owner's estimate of server time
	Net::PredictionKey key;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(actor);
		stream.Value(ability);
		stream.Value(parameter);
		stream.Value(startAt);
		stream.Value(key.client);
		stream.Value(key.sequence);
	}
};

// The behaviour selector's choice. Only the authority makes it.
struct SetBehaviour
{
	static constexpr uint16_t TYPE_ID              = 2;
	static constexpr Net::RequestCategory CATEGORY = Net::RequestCategory::GAMEPLAY;
	static constexpr uint16_t PER_MINUTE           = 600;
	Net::NetId actor                               = Net::NetId::INVALID;
	BehaviourId behaviour                          = BehaviourId::NONE;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(actor);
		stream.Value(behaviour);
	}
};

// A game mode moves its event to another phase. Only the authority makes it.
struct SetPhase
{
	static constexpr uint16_t TYPE_ID              = 3;
	static constexpr Net::RequestCategory CATEGORY = Net::RequestCategory::GAMEPLAY;
	static constexpr uint16_t PER_MINUTE           = 600;
	Net::NetId actor                               = Net::NetId::INVALID;  // the event's entity
	uint16_t phase                                 = 0;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(actor);
		stream.Value(phase);
	}
};
}  // namespace Struktur::Gameplay

STRUKTUR_NET_KNOWLEDGE(Struktur::Gameplay::SetPhase, PRIVATE_OWNED)
STRUKTUR_NET_KNOWLEDGE(Struktur::Gameplay::ActivateAbility, PRIVATE_OWNED)
STRUKTUR_NET_KNOWLEDGE(Struktur::Gameplay::SetBehaviour, PRIVATE_OWNED)

namespace Struktur::Gameplay
{
// How an ActivateAbility changes an actor's AbilityRecord. The owner (prediction) and the authority run the same two
// functions, so an accepted prediction needs no correction.
struct AbilityRules
{
	static Net::RejectReason Validate(const AbilityRecord& current, const ActivateAbility& request);
	static void Apply(AbilityRecord& record, const ActivateAbility& request);
};

// An actor's ability: the confirmed record and the owner's predicted one. A component on every actor that plays
// abilities.
using AbilityState = Net::PredictedState<AbilityRecord, ActivateAbility, AbilityRules>;
}  // namespace Struktur::Gameplay

STRUKTUR_NET_KNOWLEDGE(Struktur::Gameplay::AbilityState, PREDICTED)

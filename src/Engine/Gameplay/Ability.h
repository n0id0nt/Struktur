#pragma once

// Abilities: a montage (an animation with code) started by a request, recorded as state (docs/networking/adr/0014).
//
// An ability never changes state by itself. The accepted ActivateAbility request IS the actor's AbilityRecord: which
// ability, when it started on the server clock, and what the controller chose for it. Game code reads "when was the
// power-up activated" from the record like any other state, and every machine plays the montage from the same start
// time, so late machines skip ahead to the same point instead of starting late.

#include <array>
#include <cstdint>
#include <vector>

#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Net/Core/NetSerialise.h"
#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Gameplay
{
// What an ability type is. Immutable data, registered at startup (in C++, or by the Wren ability class).
struct AbilitySpec
{
	double durationSeconds = 1.0;
	bool locksBehaviour    = true;   // the behaviour selector may not change the behaviour until it ends
	bool overlay           = false;  // plays on the additive layer, in an OverlayAbilities slot
	double cooldownSeconds = 0.0;    // seconds after it ends before the same ability may start again
};

class AbilityRegistry
{
public:
	// False if the id is NONE or already registered (the first registration stands).
	bool Register(AbilityId id, const AbilitySpec& spec);
	const AbilitySpec* Find(AbilityId id) const;
	size_t GetCount() const;
	void Clear();

private:
	struct Entry
	{
		AbilityId id;
		AbilitySpec spec;
	};
	std::vector<Entry> m_entries;
};

// The process's ability types, filled at startup and then only read. A request's rules read it, and the rules are static.
AbilityRegistry& GetAbilityRegistry();

// An actor's current ability, as the accepted request set it. Replicated; the owner may predict it.
struct AbilityRecord
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	AbilityId ability       = AbilityId::NONE;
	Net::ServerMicros startAt = 0;  // on the server clock: every machine plays the montage from this moment
	uint16_t parameter      = 0;    // chosen by the controller, for example which celebration montage
	uint32_t seed           = 0;    // any randomness in the presentation comes from here, so machines agree
	Net::PredictionKey key;         // the owner's key, so the confirmed record is matched with its prediction

	bool operator==(const AbilityRecord&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(ability);
		stream.Value(startAt);
		stream.Value(parameter);
		stream.Value(seed);
		stream.Value(key.client);
		stream.Value(key.sequence);
	}
};

// Overlay abilities (blend actions) on the additive layer. They never lock the behaviour.
struct OverlayAbilities
{
	static constexpr uint16_t SCHEMA_VERSION = 1;
	static constexpr size_t SLOTS            = 2;
	std::array<AbilityRecord, SLOTS> slots{};

	bool operator==(const OverlayAbilities&) const = default;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		for (AbilityRecord& slot : slots)
		{
			slot.Serialise(stream);
		}
	}
};

// Where a machine is in an ability at server time `now`, in seconds. Negative before the start.
double AbilityElapsed(const AbilityRecord& record, Net::ServerMicros now);

// Whether the ability is playing at `now`.
bool AbilityActive(const AbilityRecord& record, const AbilitySpec& spec, Net::ServerMicros now);

// Whether the same ability may start again at `now`.
bool AbilityCooledDown(const AbilityRecord& record, const AbilitySpec& spec, Net::ServerMicros now);

// The behaviour selector runs on the authority only, and not while a locking ability plays.
bool MaySelect(Net::NetMode mode, const AbilityRecord& current, const AbilityRegistry& specs, Net::ServerMicros now);
}  // namespace Struktur::Gameplay

#pragma once

// Montages: how a machine plays the ability an actor's record names (docs/networking/adr/0014).
//
// Nothing here is state of the game. PlayMontages reads each actor's ability records and the server time, keeps this
// machine's own place in them (MontagePlayback, local knowledge), and answers with what happened since the last call:
// an ability started, passed a notify, ended, or was cut short because its record was replaced or rolled back. Every
// machine works from the same start time, so one that learns of an ability late joins it part way through and is at the
// same point as everyone else; the notifies it missed are not played late.
//
// An ability's code runs on those moments. It holds no data and changes no state: it presents, and on the machine that
// controls the actor it may make requests. An actor destroyed in the middle of a montage reports nothing more.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Gameplay/Ability.h"
#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "Engine/Net/Core/NetTypes.h"
#include "Engine/Net/Ecs/NetRoles.h"
#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
// A point in a montage the ability wants to hear about, in seconds from its start and no later than its duration.
struct MontageNotify
{
	double seconds = 0.0;
	uint16_t id    = 0;  // the ability's own
};

enum class MontageMomentKind : uint8_t
{
	STARTED,
	NOTIFY,
	ENDED,  // ran its whole duration
	CUT,    // its record was replaced or rolled back before that
};

const char* ToString(MontageMomentKind kind);

// The slot of an actor's full body ability. The overlay slots follow it.
inline constexpr size_t MONTAGE_FULL_BODY_SLOT = 0;
inline constexpr size_t MONTAGE_SLOTS          = 1 + OverlayAbilities::SLOTS;
// A machine that learns of an ability this late or less still plays the notifies it is just past.
inline constexpr double MONTAGE_LATE_SECONDS = 0.25;

// Something that happened to an actor's montage on this machine. `record` is the ability as it was started.
struct MontageMoment
{
	Net::NetId actor = Net::NetId::INVALID;
	entt::entity entity{entt::null};
	size_t slot            = MONTAGE_FULL_BODY_SLOT;
	MontageMomentKind kind = MontageMomentKind::STARTED;
	uint16_t notify        = 0;    // for NOTIFY
	double seconds         = 0.0;  // into the ability when this machine saw it
	AbilityRecord record;
};

// Where this machine is in one slot. Presentation reads `playing`, `record` and `seconds`.
struct MontageSlot
{
	AbilityRecord record;
	double seconds    = 0.0;
	size_t nextNotify = 0;
	bool playing      = false;
	bool finished     = false;  // this record has nothing more to play
};

// An actor's montages on this machine. PlayMontages adds it to every actor that plays abilities.
struct MontagePlayback
{
	std::array<MontageSlot, MONTAGE_SLOTS> slots{};
};

// An ability's notifies and code. An ability without an entry still starts and ends.
class MontageRegistry
{
public:
	// `outbox` is null on a machine that doesn't control the actor: it only presents.
	using CodeFunction = void (*)(const ActorContext& context, const MontageMoment& moment, Outbox* outbox);

	// False if the id is NONE or already registered (the first registration stands). `code` may be null.
	bool Register(AbilityId id, std::vector<MontageNotify> notifies, CodeFunction code = nullptr);
	// In the order of their times; empty for an ability that isn't registered.
	const std::vector<MontageNotify>& GetNotifies(AbilityId id) const;
	CodeFunction GetCode(AbilityId id) const;
	size_t GetCount() const;

private:
	struct Entry
	{
		AbilityId id;
		std::vector<MontageNotify> notifies;
		CodeFunction code;
	};
	const Entry* Find(AbilityId id) const;

	std::vector<Entry> m_entries;
};

struct MontageRun
{
	entt::registry& registry;
	Net::NetEntityMap& actors;
	const AbilityRegistry& abilities;
	const MontageRegistry& montages;
	const RequestRouter& router;
	Net::NetMode mode;
	Net::ClientId localPlayer;
	Net::ServerMicros now;
};

// Moves every actor's montages on to `run.now`, then runs the abilities' code for what happened and applies what it
// asked for. `moments` is replaced with what happened, for the game to turn into events. Main thread.
void PlayMontages(const MontageRun& run, std::vector<MontageMoment>& moments);
}  // namespace Struktur::Gameplay

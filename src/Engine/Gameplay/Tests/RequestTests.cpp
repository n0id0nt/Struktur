#include <vector>

#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayKnowledge.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using namespace Struktur::Net;

static constexpr AbilityId POWER_UP  = static_cast<AbilityId>(1);  // 2 s, locks, 3 s cooldown
static constexpr AbilityId CELEBRATE = static_cast<AbilityId>(2);  // 1 s, locks
static constexpr AbilityId SHOUT     = static_cast<AbilityId>(3);  // 1 s, does not lock
static constexpr AbilityId GLOW      = static_cast<AbilityId>(4);  // an overlay
static constexpr ClientId OWNER      = static_cast<ClientId>(7);
static constexpr ClientId STRANGER   = static_cast<ClientId>(8);
static constexpr NetId ACTOR         = static_cast<NetId>(2);

static void ResetAbilities()
{
	AbilityRegistry& specs = GetAbilityRegistry();
	specs.Clear();
	specs.Register(POWER_UP, AbilitySpec{2.0, true, false, 3.0});
	specs.Register(CELEBRATE, AbilitySpec{1.0, true, false, 0.0});
	specs.Register(SHOUT, AbilitySpec{1.0, false, false, 0.0});
	specs.Register(GLOW, AbilitySpec{4.0, false, true, 0.0});
}

// One actor owned by client 7, with the components an actor that plays abilities and runs behaviours has.
struct World
{
	entt::registry registry;
	NetEntityMap actors;
	RequestRouter router;
	std::vector<StateChange> changes;
	entt::entity actor{entt::null};

	World()
	{
		ResetAbilities();
		RegisterGameplayHandlers(router);
		actor = registry.create();
		registry.emplace<NetIdentity>(actor, ACTOR, OWNER);
		registry.emplace<AbilityState>(actor);
		registry.emplace<ActiveBehaviour>(actor);
		actors.Bind(ACTOR, actor);
	}

	RequestContext Context(ClientId client, ServerMicros now)
	{
		return RequestContext{registry, actors, client, now, &changes};
	}
	AbilityState& Ability()
	{
		return registry.get<AbilityState>(actor);
	}
};

static ActivateAbility Activate(AbilityId ability, ServerMicros startAt, uint16_t parameter = 0)
{
	ActivateAbility request;
	request.actor     = ACTOR;
	request.ability   = ability;
	request.startAt   = startAt;
	request.parameter = parameter;
	return request;
}

static RejectReason Send(World& world, ClientId client, ServerMicros now, const ActivateAbility& request)
{
	Outbox outbox;
	outbox.Send(request);
	std::vector<RejectReason> results;
	world.router.Drain(world.Context(client, now), outbox, &results);
	return results.at(0);
}

// --- ability requests ------------------------------------------------------------------------------------------

TEST_CASE("The owner's request becomes the actor's ability record, readable like any state")
{
	World world;
	CHECK(Send(world, OWNER, 1'000'000, Activate(POWER_UP, 1'000'000, 3)) == RejectReason::NONE);

	const AbilityRecord& record = world.Ability().Confirmed();
	CHECK(record.ability == POWER_UP);
	CHECK(record.startAt == 1'000'000);  // "when was the power-up activated" is just a field
	CHECK(record.parameter == 3);
	CHECK(record.seed != 0);
	CHECK(world.Ability().Predicted() == record);
	REQUIRE(world.changes.size() == 1);
	CHECK(world.changes[0].actor == ACTOR);
	CHECK(world.changes[0].requestType == ActivateAbility::TYPE_ID);
	CHECK(world.changes[0].kind == StateChange::Kind::CONFIRMED);
}

TEST_CASE("The seed depends only on the request, so every machine plays the same thing")
{
	World first;
	World second;
	Send(first, OWNER, 1'000'000, Activate(CELEBRATE, 1'000'000));
	Send(second, OWNER, 1'000'000, Activate(CELEBRATE, 1'000'000));
	CHECK(first.Ability().Confirmed().seed == second.Ability().Confirmed().seed);

	World later;
	Send(later, OWNER, 1'100'000, Activate(CELEBRATE, 1'100'000));
	CHECK(later.Ability().Confirmed().seed != first.Ability().Confirmed().seed);
}

TEST_CASE("Only the owner or the authority may ask for a player's actor to play an ability")
{
	World world;
	CHECK(Send(world, STRANGER, 1'000'000, Activate(POWER_UP, 1'000'000)) == RejectReason::NOT_PERMITTED);
	CHECK(world.Ability().Confirmed().ability == AbilityId::NONE);
	CHECK(world.changes.empty());
	// The authority's own requests (a game mode, an AI) may touch any actor.
	CHECK(Send(world, ClientId::SERVER, 1'000'000, Activate(POWER_UP, 1'000'000)) == RejectReason::NONE);
	CHECK(world.Ability().Confirmed().ability == POWER_UP);
}

TEST_CASE("A locking ability keeps the actor from starting another until it ends")
{
	World world;
	CHECK(Send(world, OWNER, 1'000'000, Activate(POWER_UP, 1'000'000)) == RejectReason::NONE);
	CHECK(Send(world, OWNER, 2'000'000, Activate(CELEBRATE, 2'000'000)) == RejectReason::WRONG_PHASE);
	CHECK(world.Ability().Confirmed().ability == POWER_UP);  // unchanged
	CHECK(Send(world, OWNER, 3'000'000, Activate(CELEBRATE, 3'000'000)) == RejectReason::NONE);
	CHECK(world.Ability().Confirmed().ability == CELEBRATE);
}

TEST_CASE("An ability that doesn't lock may be replaced while it plays")
{
	World world;
	CHECK(Send(world, OWNER, 1'000'000, Activate(SHOUT, 1'000'000)) == RejectReason::NONE);
	CHECK(Send(world, OWNER, 1'500'000, Activate(CELEBRATE, 1'500'000)) == RejectReason::NONE);
	CHECK(world.Ability().Confirmed().ability == CELEBRATE);
}

TEST_CASE("The same ability waits out its cooldown")
{
	World world;
	CHECK(Send(world, OWNER, 0, Activate(POWER_UP, 0)) == RejectReason::NONE);
	// It ended at 2 s and cools for 3 s more: not before 5 s.
	CHECK(Send(world, OWNER, 4'000'000, Activate(POWER_UP, 4'000'000)) == RejectReason::WRONG_PHASE);
	CHECK(Send(world, OWNER, 5'000'000, Activate(POWER_UP, 5'000'000)) == RejectReason::NONE);
	CHECK(world.Ability().Confirmed().startAt == 5'000'000);
}

TEST_CASE("An unknown ability, an overlay, an unknown actor and a missing component are refused")
{
	World world;
	CHECK(Send(world, OWNER, 1'000'000, Activate(static_cast<AbilityId>(99), 1'000'000)) ==
	      RejectReason::INVALID_VALUE);
	CHECK(Send(world, OWNER, 1'000'000, Activate(GLOW, 1'000'000)) == RejectReason::INVALID_VALUE);  // overlays differ

	ActivateAbility elsewhere = Activate(POWER_UP, 1'000'000);
	elsewhere.actor           = static_cast<NetId>(99);
	CHECK(Send(world, OWNER, 1'000'000, elsewhere) == RejectReason::INVALID_VALUE);

	const entt::entity bare = world.registry.create();
	world.registry.emplace<NetIdentity>(bare, static_cast<NetId>(5), OWNER);
	world.actors.Bind(static_cast<NetId>(5), bare);
	ActivateAbility toBare = Activate(POWER_UP, 1'000'000);
	toBare.actor           = static_cast<NetId>(5);
	CHECK(Send(world, OWNER, 1'000'000, toBare) == RejectReason::INVALID_VALUE);
	CHECK(world.changes.empty());
}

TEST_CASE("A start time too far from the authority's clock is replaced by it")
{
	World within;
	Send(within, OWNER, 1'000'000, Activate(POWER_UP, 800'000));  // 200 ms in the past: kept
	CHECK(within.Ability().Confirmed().startAt == 800'000);

	World old;
	Send(old, OWNER, 1'000'000, Activate(POWER_UP, 500'000));  // 500 ms in the past: now
	CHECK(old.Ability().Confirmed().startAt == 1'000'000);

	World future;
	Send(future, OWNER, 1'000'000, Activate(POWER_UP, 1'400'000));  // not yet happened: now
	CHECK(future.Ability().Confirmed().startAt == 1'000'000);
}

TEST_CASE("An owner's predicted ability rolls back when the authority rejects it")
{
	World world;
	// The owner predicts a power-up on its own copy of the state; meanwhile the authority applied a stunning ability.
	AbilityState owner;
	AbilityState::Change change = AbilityState::Change::NONE;
	const RequestId id{OWNER, 1};
	CHECK(owner.Predict(id, Activate(POWER_UP, 3'000'000), change) == RejectReason::NONE);
	CHECK(owner.Predicted().ability == POWER_UP);

	AbilityState authority;
	authority.ApplyAsAuthority(Activate(CELEBRATE, 2'800'000), change);
	CHECK(authority.ApplyAsAuthority(Activate(POWER_UP, 3'000'000), change) == RejectReason::WRONG_PHASE);

	// The owner learns the confirmed record first, then the rejection.
	CHECK(owner.OnConfirmed(authority.Confirmed(), authority.GetVersion()) == AbilityState::Change::CONFIRMED);
	CHECK(owner.Predicted().ability == CELEBRATE);
	CHECK(owner.OnRejected(id) == AbilityState::Change::NONE);
	CHECK(owner.GetPendingCount() == 0);
}

// --- behaviours -----------------------------------------------------------------------------------------------

static constexpr BehaviourId RIDING     = static_cast<BehaviourId>(1);
static constexpr BehaviourId CELEBRATING = static_cast<BehaviourId>(2);

struct RidingBehaviour
{
	static constexpr BehaviourId ID = RIDING;
	void Update(const ActorContext&, Outbox&) const {}
};

// Plays the celebrate ability once, then asks for riding again when it has ended.
struct CelebratingBehaviour
{
	static constexpr BehaviourId ID = CELEBRATING;
	void Update(const ActorContext& context, Outbox& outbox) const
	{
		const AbilityState& state   = context.registry->get<AbilityState>(context.entity);
		const AbilityRecord& record = state.Predicted();
		const AbilitySpec* spec     = GetAbilityRegistry().Find(CELEBRATE);
		if (record.ability != CELEBRATE)
		{
			outbox.Send(Activate(CELEBRATE, context.now));
		}
		else if (!AbilityActive(record, *spec, context.now))
		{
			SetBehaviour request;
			request.actor     = context.actor;
			request.behaviour = RIDING;
			outbox.Send(request);
		}
	}
};

TEST_CASE("A behaviour's requests are applied in the frame they are made, as in single player")
{
	World world;
	BehaviourRegistry behaviours;
	behaviours.Register<RidingBehaviour>();
	behaviours.Register<CelebratingBehaviour>();
	world.registry.get<ActiveBehaviour>(world.actor).id = CELEBRATING;

	// One net tick a frame. Each frame the actor's controller runs its behaviour, then the request system drains the
	// outbox as the authority; the selector's SetBehaviour is the authority's own.
	std::vector<BehaviourId> seen;
	std::vector<AbilityId> abilities;
	Outbox outbox;
	for (int frame = 0; frame < 40; ++frame)
	{
		const ServerMicros now = 1'000'000 + frame * 50'000;
		ActorContext context;
		context.actor    = ACTOR;
		context.entity   = world.actor;
		context.registry = &world.registry;
		context.now      = now;
		behaviours.Run(world.registry.get<ActiveBehaviour>(world.actor).id, context, outbox);
		world.router.Drain(world.Context(ClientId::SERVER, now), outbox);
		seen.push_back(world.registry.get<ActiveBehaviour>(world.actor).id);
		abilities.push_back(world.Ability().Confirmed().ability);
	}
	// Frame 0 starts the ability in the frame it was asked for; the behaviour stays until the ability ends, then
	// hands the actor back to riding.
	CHECK(abilities[0] == CELEBRATE);
	CHECK(seen[0] == CELEBRATING);
	CHECK(seen[19] == CELEBRATING);  // 0.95 s in: still playing
	CHECK(seen[20] == RIDING);       // 1.0 s: ended, so the behaviour asked for riding and got it at once
	CHECK(seen[39] == RIDING);
	CHECK(world.Ability().Confirmed().startAt == 1'000'000);
}

TEST_CASE("Only the authority's own requests may change an actor's behaviour")
{
	World world;
	SetBehaviour request;
	request.actor     = ACTOR;
	request.behaviour = CELEBRATING;
	Outbox outbox;
	outbox.Send(request);

	std::vector<RejectReason> results;
	world.router.Drain(world.Context(OWNER, 0), outbox, &results);  // even the owner may not
	REQUIRE(results.size() == 1);
	CHECK(results[0] == RejectReason::NOT_PERMITTED);
	CHECK(world.registry.get<ActiveBehaviour>(world.actor).id == BehaviourId::NONE);

	outbox.Send(request);
	results.clear();
	world.router.Drain(world.Context(ClientId::SERVER, 0), outbox, &results);
	CHECK(results[0] == RejectReason::NONE);
	CHECK(world.registry.get<ActiveBehaviour>(world.actor).id == CELEBRATING);
	REQUIRE(world.changes.size() == 1);

	// The same choice again changes nothing, so reports nothing.
	outbox.Send(request);
	world.router.Drain(world.Context(ClientId::SERVER, 0), outbox);
	CHECK(world.changes.size() == 1);
}

// --- the router -----------------------------------------------------------------------------------------------

TEST_CASE("The router refuses a type nobody handles and a body that doesn't decode")
{
	World world;
	const RequestContext context = world.Context(ClientId::SERVER, 0);
	CHECK(world.router.Apply(context, 999, {}) == RejectReason::MALFORMED);
	CHECK(world.router.Apply(context, ActivateAbility::TYPE_ID, std::vector<uint8_t>{1, 2}) == RejectReason::MALFORMED);
	CHECK(world.router.Apply(context, SetBehaviour::TYPE_ID, {}) == RejectReason::MALFORMED);
}

TEST_CASE("A request type is handled by one handler")
{
	World world;
	CHECK(world.router.GetCount() == 3);
	CHECK_FALSE(world.router.Register(ActivateAbility::TYPE_ID, nullptr));
	CHECK(world.router.GetCount() == 3);
}

TEST_CASE("Draining applies every request in order, empties the outbox and counts the rejections")
{
	World world;
	Outbox outbox;
	outbox.Send(Activate(POWER_UP, 1'000'000));    // accepted
	outbox.Send(Activate(CELEBRATE, 1'200'000));   // locked out
	outbox.Send(Activate(static_cast<AbilityId>(99), 1'200'000));  // unknown
	std::vector<RejectReason> results;
	const size_t rejected = world.router.Drain(world.Context(OWNER, 1'200'000), outbox, &results);
	CHECK(rejected == 2);
	CHECK(outbox.GetCount() == 0);
	REQUIRE(results.size() == 3);
	CHECK(results[0] == RejectReason::NONE);
	CHECK(results[1] == RejectReason::WRONG_PHASE);
	CHECK(results[2] == RejectReason::INVALID_VALUE);
}

TEST_CASE("The gameplay components carry knowledge classes and round-trip")
{
	static_assert(AllTagged<Controller, ActiveBehaviour, AbilityRecord, OverlayAbilities, AbilityState, ActivateAbility,
	                        SetBehaviour, NetIdentity>());
	static_assert(ServerAuthored<ActiveBehaviour> && ServerAuthored<Controller>);
	static_assert(ClientSourced<ActivateAbility> && ClientSourced<SetBehaviour>);
	static_assert(!NetVisible<ServerAuthority>);

	Controller controller;
	controller.by = ControlledBy::AI;
	Controller decodedController;
	REQUIRE(Decode(Encode(controller), decodedController));
	CHECK(decodedController == controller);

	ActiveBehaviour active;
	active.id = CELEBRATING;
	ActiveBehaviour decodedActive;
	REQUIRE(Decode(Encode(active), decodedActive));
	CHECK(decodedActive == active);

	ActivateAbility request = Activate(POWER_UP, 123456789, 4);
	request.key             = PredictionKey{OWNER, 9};
	ActivateAbility decoded;
	REQUIRE(Decode(Encode(request), decoded));
	CHECK(decoded.actor == ACTOR);
	CHECK(decoded.ability == POWER_UP);
	CHECK(decoded.startAt == 123456789);
	CHECK(decoded.parameter == 4);
	CHECK(decoded.key == request.key);
}

// --- game modes -------------------------------------------------------------------------------------------------

TEST_CASE("Only the authority moves a mode's phase, and the change and its time are state")
{
	World world;
	world.registry.emplace<GameModeState>(world.actor);
	SetPhase request;
	request.actor = ACTOR;
	request.phase = 2;
	Outbox outbox;
	outbox.Send(request);
	std::vector<RejectReason> results;
	world.router.Drain(world.Context(OWNER, 500'000), outbox, &results);
	CHECK(results[0] == RejectReason::NOT_PERMITTED);
	CHECK(world.registry.get<GameModeState>(world.actor).phase == 0);

	outbox.Send(request);
	results.clear();
	world.router.Drain(world.Context(ClientId::SERVER, 1'000'000), outbox, &results);
	CHECK(results[0] == RejectReason::NONE);
	CHECK(world.registry.get<GameModeState>(world.actor).phase == 2);
	CHECK(world.registry.get<GameModeState>(world.actor).phaseStartedAt == 1'000'000);
	REQUIRE(world.changes.size() == 1);
	CHECK(world.changes[0].requestType == SetPhase::TYPE_ID);

	// The same phase again keeps the time it started and reports nothing.
	outbox.Send(request);
	world.router.Drain(world.Context(ClientId::SERVER, 5'000'000), outbox);
	CHECK(world.registry.get<GameModeState>(world.actor).phaseStartedAt == 1'000'000);
	CHECK(world.changes.size() == 1);
}

TEST_CASE("A phase needs an event with a game mode state, and zero is not a phase")
{
	World world;
	SetPhase request;
	request.actor = ACTOR;
	request.phase = 1;
	const RequestContext authority = world.Context(ClientId::SERVER, 0);
	CHECK(world.router.Apply(authority, SetPhase::TYPE_ID, Encode(request)) == RejectReason::INVALID_VALUE);
	world.registry.emplace<GameModeState>(world.actor);
	request.phase = 0;
	CHECK(world.router.Apply(authority, SetPhase::TYPE_ID, Encode(request)) == RejectReason::INVALID_VALUE);

	GameModeState state;
	state.phase          = 3;
	state.phaseStartedAt = 42;
	GameModeState decoded;
	REQUIRE(Decode(Encode(state), decoded));
	CHECK(decoded == state);
}

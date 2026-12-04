#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "Engine/Gameplay/ScriptValues.h"
#include "Engine/Gameplay/Selector.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using namespace Struktur::Net;

static constexpr BehaviourId RIDE  = static_cast<BehaviourId>(1);
static constexpr BehaviourId COAST = static_cast<BehaviourId>(2);
static constexpr SelectorId PICK   = static_cast<SelectorId>(1);
static constexpr AbilityId CHEER   = static_cast<AbilityId>(40);

// What the selector looks at, standing in for state a game would have.
struct Tired
{
	bool value = false;
};

static BehaviourId PickByTiredness(const ActorContext& context)
{
	const Tired* tired = context.registry->try_get<Tired>(context.entity);
	return tired != nullptr && tired->value ? COAST : RIDE;
}

static BehaviourId KeepCurrent(const ActorContext&)
{
	return BehaviourId::NONE;
}

struct SelectorWorld
{
	entt::registry registry;
	NetEntityMap actors;
	SelectorRegistry selectors;
	AbilityRegistry& abilities = GetAbilityRegistry();
	RequestRouter router;
	entt::entity entity = entt::null;
	NetId id            = static_cast<NetId>(7);

	SelectorWorld()
	{
		RegisterGameplayHandlers(router);
		selectors.Register(PICK, &PickByTiredness);
		abilities.Register(CHEER, AbilitySpec{2.0, true, false, 0.0});
		entity = registry.create();
		registry.emplace<NetIdentity>(entity, id, ClientId::SERVER);
		registry.emplace<ActiveBehaviour>(entity);
		registry.emplace<BehaviourSelector>(entity, BehaviourSelector{PICK});
		registry.emplace<AbilityState>(entity);
		registry.emplace<Tired>(entity);
		actors.Bind(id, entity);
		MarkForSelection(registry, entity);
	}

	size_t Run(ServerMicros now, NetMode mode = NetMode::STANDALONE)
	{
		return RunSelectors(SelectionContext{registry, actors, selectors, abilities, router, mode, now});
	}

	BehaviourId Behaviour() const
	{
		return registry.get<ActiveBehaviour>(entity).id;
	}
};

TEST_CASE("A marked actor is given the behaviour its selector chooses, once")
{
	SelectorWorld world;
	CHECK(world.Run(0) == 1);
	CHECK(world.Behaviour() == RIDE);
	CHECK_FALSE(world.registry.all_of<SelectionNeeded>(world.entity));

	// Nothing marked it, so a change it would care about is not seen.
	world.registry.get<Tired>(world.entity).value = true;
	CHECK(world.Run(1) == 0);
	CHECK(world.Behaviour() == RIDE);

	MarkForSelection(world.registry, world.entity);
	CHECK(world.Run(2) == 1);
	CHECK(world.Behaviour() == COAST);
}

TEST_CASE("Only the authority selects, and the mark waits for it")
{
	SelectorWorld world;
	CHECK(world.Run(0, NetMode::CLIENT) == 0);
	CHECK(world.Behaviour() == BehaviourId::NONE);
	CHECK(world.registry.all_of<SelectionNeeded>(world.entity));
}

TEST_CASE("A locking ability holds the choice until it ends")
{
	SelectorWorld world;
	world.Run(0);
	world.registry.get<Tired>(world.entity).value = true;

	ActivateAbility cheer;
	cheer.actor   = world.id;
	cheer.ability = CHEER;
	cheer.startAt = 1'000'000;
	Outbox outbox;
	outbox.Send(cheer);
	const RequestContext authority{world.registry, world.actors, ClientId::SERVER, 1'000'000, nullptr};
	REQUIRE(world.router.Drain(authority, outbox) == 0);
	CHECK(world.registry.all_of<SelectionNeeded>(world.entity));

	CHECK(world.Run(2'000'000) == 0);
	CHECK(world.Behaviour() == RIDE);
	CHECK(world.registry.all_of<SelectionNeeded>(world.entity));

	CHECK(world.Run(3'100'000) == 1);
	CHECK(world.Behaviour() == COAST);
}

TEST_CASE("A new phase marks every actor that has a selector")
{
	SelectorWorld world;
	world.Run(0);
	const entt::entity event = world.registry.create();
	const NetId eventId      = static_cast<NetId>(8);
	world.registry.emplace<GameModeState>(event);
	world.actors.Bind(eventId, event);

	SetPhase phase;
	phase.actor = eventId;
	phase.phase = 2;
	Outbox outbox;
	outbox.Send(phase);
	const RequestContext authority{world.registry, world.actors, ClientId::SERVER, 10, nullptr};
	REQUIRE(world.router.Drain(authority, outbox) == 0);
	CHECK(world.registry.all_of<SelectionNeeded>(world.entity));
	CHECK_FALSE(world.registry.all_of<SelectionNeeded>(event));
}

TEST_CASE("A selector that answers NONE, or isn't registered, changes nothing")
{
	SelectorWorld world;
	world.Run(0);
	CHECK(world.selectors.Register(static_cast<SelectorId>(2), &KeepCurrent));
	for (const int selector : {2, 99})
	{
		world.registry.get<BehaviourSelector>(world.entity).id = static_cast<SelectorId>(selector);
		MarkForSelection(world.registry, world.entity);
		CHECK(world.Run(1) == 0);
		CHECK(world.Behaviour() == RIDE);
		CHECK_FALSE(world.registry.all_of<SelectionNeeded>(world.entity));
	}
}

TEST_CASE("The selector registry refuses NONE and a second registration")
{
	SelectorRegistry selectors;
	CHECK_FALSE(selectors.Register(SelectorId::NONE, &KeepCurrent));
	CHECK(selectors.Register(PICK, &KeepCurrent));
	CHECK_FALSE(selectors.Register(PICK, &PickByTiredness));
	CHECK(selectors.GetCount() == 1);
}

static ScriptValue ReadTired(const entt::registry& registry, entt::entity entity)
{
	const Tired* tired = registry.try_get<Tired>(entity);
	return tired == nullptr ? ScriptValue{} : ScriptValue{tired->value};
}

TEST_CASE("Script values are found by source and name")
{
	ScriptValues values;
	CHECK(values.Register(ScriptSource::STATE, "tired", &ReadTired));
	CHECK_FALSE(values.Register(ScriptSource::STATE, "tired", &ReadTired));
	CHECK(values.Find(ScriptSource::STATE, "tired") == &ReadTired);
	CHECK(values.Find(ScriptSource::BLACKBOARD, "tired") == nullptr);
	CHECK(values.Find(ScriptSource::STATE, "fresh") == nullptr);
}

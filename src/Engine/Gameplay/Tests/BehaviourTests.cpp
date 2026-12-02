#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using namespace Struktur::Net;

static constexpr BehaviourId IDLE  = static_cast<BehaviourId>(1);
static constexpr BehaviourId SPRINT = static_cast<BehaviourId>(2);
static constexpr AbilityId BOOST   = static_cast<AbilityId>(5);

// Does nothing.
struct IdleBehaviour
{
	static constexpr BehaviourId ID = IDLE;
	void Update(const ActorContext&, Outbox&) const {}
};

// Asks for the boost ability every time it runs.
struct SprintBehaviour
{
	static constexpr BehaviourId ID = SPRINT;
	void Update(const ActorContext& context, Outbox& outbox) const
	{
		ActivateAbility request;
		request.actor   = context.actor;
		request.ability = BOOST;
		request.startAt = context.now;
		outbox.Send(request);
	}
};

// Keeps a count in itself: not allowed, because a behaviour holds no data.
struct StatefulBehaviour
{
	static constexpr BehaviourId ID = static_cast<BehaviourId>(3);
	int remembered                  = 0;
	void Update(const ActorContext&, Outbox&) const {}
};

// Has no id.
struct AnonymousBehaviour
{
	void Update(const ActorContext&, Outbox&) const {}
};

static_assert(Behaviour<IdleBehaviour>);
static_assert(Behaviour<SprintBehaviour>);
static_assert(!Behaviour<StatefulBehaviour>, "a behaviour with member data is refused: state lives in components");
static_assert(!Behaviour<AnonymousBehaviour>, "a behaviour needs an id");

TEST_CASE("The outbox keeps requests in the order they were made, with their type and body")
{
	Outbox outbox;
	CHECK(outbox.GetCount() == 0);

	ActivateAbility first;
	first.ability = BOOST;
	SetBehaviour second;
	second.behaviour = SPRINT;
	outbox.Send(first);
	outbox.Send(second);

	REQUIRE(outbox.GetCount() == 2);
	CHECK(outbox.GetType(0) == ActivateAbility::TYPE_ID);
	CHECK(outbox.GetType(1) == SetBehaviour::TYPE_ID);
	ActivateAbility decodedFirst;
	REQUIRE(Decode(outbox.GetBody(0), decodedFirst));
	CHECK(decodedFirst.ability == BOOST);
	SetBehaviour decodedSecond;
	REQUIRE(Decode(outbox.GetBody(1), decodedSecond));
	CHECK(decodedSecond.behaviour == SPRINT);

	outbox.Clear();
	CHECK(outbox.GetCount() == 0);
}

TEST_CASE("The registry runs the behaviour with the id it is given")
{
	BehaviourRegistry behaviours;
	CHECK(behaviours.Register<IdleBehaviour>());
	CHECK(behaviours.Register<SprintBehaviour>());
	CHECK(behaviours.GetCount() == 2);
	CHECK(behaviours.Contains(SPRINT));
	CHECK_FALSE(behaviours.Contains(static_cast<BehaviourId>(9)));

	ActorContext context;
	context.actor = static_cast<NetId>(2);
	context.now   = 1'500'000;

	Outbox outbox;
	CHECK(behaviours.Run(IDLE, context, outbox));
	CHECK(outbox.GetCount() == 0);
	CHECK(behaviours.Run(SPRINT, context, outbox));
	REQUIRE(outbox.GetCount() == 1);
	ActivateAbility request;
	REQUIRE(Decode(outbox.GetBody(0), request));
	CHECK(request.actor == static_cast<NetId>(2));
	CHECK(request.ability == BOOST);
	CHECK(request.startAt == 1'500'000);
}

TEST_CASE("An unknown behaviour id is not run")
{
	BehaviourRegistry behaviours;
	behaviours.Register<IdleBehaviour>();
	Outbox outbox;
	CHECK_FALSE(behaviours.Run(static_cast<BehaviourId>(9), ActorContext{}, outbox));
	CHECK_FALSE(behaviours.Run(BehaviourId::NONE, ActorContext{}, outbox));
	CHECK(outbox.GetCount() == 0);
}

TEST_CASE("A behaviour id is registered once")
{
	BehaviourRegistry behaviours;
	CHECK(behaviours.Register<IdleBehaviour>());
	CHECK_FALSE(behaviours.Register<IdleBehaviour>());
	CHECK(behaviours.GetCount() == 1);
}

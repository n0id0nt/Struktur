#include <string>
#include <vector>

#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/Montage.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using namespace Struktur::Net;

// Two seconds with two notifies, an ability it can be replaced by, and one an ability's code asks for.
static constexpr AbilityId COMPLAIN = static_cast<AbilityId>(60);
static constexpr AbilityId WAVE     = static_cast<AbilityId>(61);
static constexpr AbilityId BOW      = static_cast<AbilityId>(62);

static constexpr uint16_t SHOUT = 1;
static constexpr uint16_t SIGH  = 2;

static constexpr ServerMicros SECOND = 1'000'000;
static constexpr ClientId PLAYER     = static_cast<ClientId>(1);

// How many moments a code saw with an outbox to ask for things.
struct Asked
{
	int count = 0;
};

static Asked s_asked;

static void BowAfterComplaining(const ActorContext& context, const MontageMoment& moment, Outbox* outbox)
{
	if (outbox == nullptr || moment.kind != MontageMomentKind::ENDED)
	{
		return;
	}
	++s_asked.count;
	ActivateAbility request;
	request.actor   = context.actor;
	request.ability = BOW;
	request.startAt = context.now;
	outbox->Send(request);
}

struct Stage
{
	entt::registry registry;
	NetEntityMap actors;
	MontageRegistry montages;
	RequestRouter router;
	std::vector<MontageMoment> moments;
	entt::entity entity = entt::null;
	NetId id            = static_cast<NetId>(9);

	explicit Stage(MontageRegistry::CodeFunction code = nullptr, ControlledBy by = ControlledBy::PLAYER)
	{
		// The process's ability types: registering again is refused, which is fine.
		GetAbilityRegistry().Register(COMPLAIN, AbilitySpec{2.0, true, false, 0.0});
		GetAbilityRegistry().Register(WAVE, AbilitySpec{1.0, false, false, 0.0});
		GetAbilityRegistry().Register(BOW, AbilitySpec{1.0, false, false, 0.0});
		RegisterGameplayHandlers(router);
		montages.Register(COMPLAIN, {{1.5, SIGH}, {0.5, SHOUT}}, code);
		entity = registry.create();
		registry.emplace<NetIdentity>(entity, id, PLAYER);
		registry.emplace<Controller>(entity, Controller{by});
		registry.emplace<AbilityState>(entity);
		actors.Bind(id, entity);
	}

	// What happened, as "kind" or "notify 1", in order.
	std::vector<std::string> Play(ServerMicros now, NetMode mode = NetMode::STANDALONE)
	{
		PlayMontages(MontageRun{registry, actors, GetAbilityRegistry(), montages, router, mode, PLAYER, now}, moments);
		std::vector<std::string> seen;
		for (const MontageMoment& moment : moments)
		{
			std::string text = ToString(moment.kind);
			if (moment.kind == MontageMomentKind::NOTIFY)
			{
				text += " " + std::to_string(moment.notify);
			}
			seen.push_back(text);
		}
		return seen;
	}

	AbilityState& Ability()
	{
		return registry.get<AbilityState>(entity);
	}

	void Confirm(AbilityId ability, ServerMicros startAt, PredictionKey key = {})
	{
		AbilityRecord record;
		record.ability = ability;
		record.startAt = startAt;
		record.key     = key;
		Ability().OnConfirmed(record, Ability().GetVersion() + 1);
	}
};

using Seen = std::vector<std::string>;

TEST_CASE("A montage starts, passes its notifies in order and ends, once")
{
	Stage stage;
	CHECK(stage.Play(0) == Seen{});
	stage.Confirm(COMPLAIN, 10 * SECOND);
	CHECK(stage.Play(10 * SECOND - 1) == Seen{});  // not started yet
	CHECK(stage.Play(10 * SECOND) == Seen{"started"});
	CHECK(stage.Play(10 * SECOND + 600'000) == Seen{"notify 1"});
	CHECK(stage.Play(10 * SECOND + 700'000) == Seen{});
	CHECK(stage.Play(12 * SECOND) == Seen{"notify 2", "ended"});
	CHECK(stage.Play(13 * SECOND) == Seen{});
	CHECK_FALSE(stage.registry.get<MontagePlayback>(stage.entity).slots[MONTAGE_FULL_BODY_SLOT].playing);
}

TEST_CASE("A machine that hears late joins the montage where everyone else is")
{
	Stage first;
	Stage late;
	first.Confirm(COMPLAIN, SECOND);
	late.Confirm(COMPLAIN, SECOND);
	first.Play(SECOND);
	first.Play(2 * SECOND);

	CHECK(late.Play(2 * SECOND) == Seen{"started"});  // the shout, half a second gone, is not played late
	const MontageSlot& early  = first.registry.get<MontagePlayback>(first.entity).slots[MONTAGE_FULL_BODY_SLOT];
	const MontageSlot& joined = late.registry.get<MontagePlayback>(late.entity).slots[MONTAGE_FULL_BODY_SLOT];
	CHECK(joined.seconds == early.seconds);
	CHECK(joined.nextNotify == early.nextNotify);

	// Only just past a notify: it is still played.
	Stage barely;
	barely.Confirm(COMPLAIN, SECOND);
	CHECK(barely.Play(SECOND + 600'000) == Seen{"started", "notify 1"});

	// Long over: nothing at all.
	Stage after;
	after.Confirm(COMPLAIN, SECOND);
	CHECK(after.Play(60 * SECOND) == Seen{});
}

TEST_CASE("A replaced montage is cut, unless it had already run out")
{
	Stage stage;
	stage.Confirm(WAVE, SECOND);
	stage.Play(SECOND);
	stage.Confirm(BOW, SECOND + 400'000);
	CHECK(stage.Play(SECOND + 400'000) == Seen{"cut", "started"});
	// The bow ran out between two calls, and the next ability had already replaced its record.
	stage.Confirm(WAVE, 5 * SECOND);
	CHECK(stage.Play(5 * SECOND) == Seen{"ended", "started"});
}

TEST_CASE("A rejected prediction cuts the montage; a confirmed one that moves the start does not restart it")
{
	Stage stage;
	ActivateAbility request;
	request.actor   = stage.id;
	request.ability = COMPLAIN;
	request.startAt = SECOND;
	request.key     = PredictionKey{PLAYER, 1};
	AbilityState::Change change = AbilityState::Change::NONE;
	REQUIRE(stage.Ability().Predict(RequestId{PLAYER, 1}, request, change) == RejectReason::NONE);
	CHECK(stage.Play(SECOND) == Seen{"started"});
	stage.Ability().OnRejected(RequestId{PLAYER, 1});
	CHECK(stage.Play(SECOND + 100'000) == Seen{"cut"});

	request.startAt = 5 * SECOND;
	request.key     = PredictionKey{PLAYER, 2};
	REQUIRE(stage.Ability().Predict(RequestId{PLAYER, 2}, request, change) == RejectReason::NONE);
	CHECK(stage.Play(5 * SECOND) == Seen{"started"});
	stage.Ability().OnAccepted(RequestId{PLAYER, 2}, 2);
	stage.Confirm(COMPLAIN, 5 * SECOND + 50'000, PredictionKey{PLAYER, 2});
	CHECK(stage.Play(5 * SECOND + 100'000) == Seen{});
}

TEST_CASE("An ability's code asks for things only on the machine that controls the actor")
{
	s_asked = Asked{};
	Stage mine(&BowAfterComplaining);
	mine.Confirm(COMPLAIN, SECOND);
	mine.Play(SECOND);
	mine.Play(3 * SECOND);
	CHECK(s_asked.count == 1);
	CHECK(mine.Ability().Confirmed().ability == BOW);
	CHECK(mine.Play(3 * SECOND) == Seen{"started"});

	// An AI's actor, seen by a client: it presents and asks for nothing.
	s_asked = Asked{};
	Stage theirs(&BowAfterComplaining, ControlledBy::AI);
	theirs.Confirm(COMPLAIN, SECOND);
	theirs.Play(SECOND, NetMode::CLIENT);
	theirs.Play(3 * SECOND, NetMode::CLIENT);
	CHECK(s_asked.count == 0);
	CHECK(theirs.Ability().Confirmed().ability == COMPLAIN);
}

TEST_CASE("Overlay slots play beside the full body ability")
{
	Stage stage;
	stage.Confirm(COMPLAIN, SECOND);
	OverlayAbilities& overlays   = stage.registry.emplace<OverlayAbilities>(stage.entity);
	overlays.slots[1].ability    = WAVE;
	overlays.slots[1].startAt    = SECOND;
	CHECK(stage.Play(SECOND) == Seen{"started", "started"});
	REQUIRE(stage.moments.size() == 2);
	CHECK(stage.moments[0].slot == MONTAGE_FULL_BODY_SLOT);
	CHECK(stage.moments[1].slot == 2);
	stage.registry.remove<OverlayAbilities>(stage.entity);
	CHECK(stage.Play(SECOND + 100'000) == Seen{"cut"});
}

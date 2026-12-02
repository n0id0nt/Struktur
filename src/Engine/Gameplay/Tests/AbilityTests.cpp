#include "Engine/Gameplay/Ability.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using namespace Struktur::Net;

static constexpr AbilityId POWER_UP  = static_cast<AbilityId>(1);
static constexpr AbilityId CELEBRATE = static_cast<AbilityId>(2);

static AbilityRegistry MakeSpecs()
{
	AbilityRegistry specs;
	specs.Register(POWER_UP, AbilitySpec{2.0, true, false, 3.0});
	specs.Register(CELEBRATE, AbilitySpec{1.0, false, false, 0.0});
	return specs;
}

static AbilityRecord Started(AbilityId ability, ServerMicros startAt)
{
	AbilityRecord record;
	record.ability = ability;
	record.startAt = startAt;
	return record;
}

TEST_CASE("The registry holds each ability once and never the none id")
{
	AbilityRegistry specs;
	CHECK(specs.Register(POWER_UP, AbilitySpec{2.0, true, false, 0.0}));
	CHECK_FALSE(specs.Register(POWER_UP, AbilitySpec{9.0, false, false, 0.0}));  // the first one stands
	CHECK_FALSE(specs.Register(AbilityId::NONE, AbilitySpec{}));
	CHECK(specs.GetCount() == 1);
	REQUIRE(specs.Find(POWER_UP) != nullptr);
	CHECK(specs.Find(POWER_UP)->durationSeconds == 2.0);
	CHECK(specs.Find(CELEBRATE) == nullptr);
	specs.Clear();
	CHECK(specs.GetCount() == 0);
}

TEST_CASE("Elapsed time counts from the start on the server clock")
{
	const AbilityRecord record = Started(POWER_UP, 5'000'000);
	CHECK(AbilityElapsed(record, 5'000'000) == doctest::Approx(0.0));
	CHECK(AbilityElapsed(record, 5'150'000) == doctest::Approx(0.15));
	CHECK(AbilityElapsed(record, 4'500'000) == doctest::Approx(-0.5));
}

TEST_CASE("An ability is active from its start until its duration is up")
{
	const AbilitySpec spec{2.0, true, false, 0.0};
	const AbilityRecord record = Started(POWER_UP, 1'000'000);
	CHECK_FALSE(AbilityActive(record, spec, 999'999));    // not yet
	CHECK(AbilityActive(record, spec, 1'000'000));
	CHECK(AbilityActive(record, spec, 2'999'999));
	CHECK_FALSE(AbilityActive(record, spec, 3'000'000));  // over
	CHECK_FALSE(AbilityActive(AbilityRecord{}, spec, 1'000'000));  // none playing
}

TEST_CASE("The same ability may start again once it has ended and cooled down")
{
	const AbilitySpec spec{2.0, true, false, 3.0};
	const AbilityRecord record = Started(POWER_UP, 0);
	CHECK_FALSE(AbilityCooledDown(record, spec, 1'000'000));  // playing
	CHECK_FALSE(AbilityCooledDown(record, spec, 4'999'999));  // ended, cooling
	CHECK(AbilityCooledDown(record, spec, 5'000'000));
	CHECK(AbilityCooledDown(AbilityRecord{}, spec, 0));       // nothing to wait for
}

TEST_CASE("The selector runs on the authority, and not while a locking ability plays")
{
	const AbilityRegistry specs = MakeSpecs();
	const AbilityRecord locking = Started(POWER_UP, 0);
	const AbilityRecord free    = Started(CELEBRATE, 0);

	CHECK_FALSE(MaySelect(NetMode::LISTEN_SERVER, locking, specs, 1'000'000));  // locked while it plays
	CHECK(MaySelect(NetMode::LISTEN_SERVER, locking, specs, 2'000'000));        // ended
	CHECK(MaySelect(NetMode::LISTEN_SERVER, free, specs, 500'000));             // a non-locking ability
	CHECK(MaySelect(NetMode::STANDALONE, AbilityRecord{}, specs, 0));
	CHECK(MaySelect(NetMode::DEDICATED_SERVER, AbilityRecord{}, specs, 0));
	CHECK_FALSE(MaySelect(NetMode::CLIENT, AbilityRecord{}, specs, 9'000'000));  // a client never selects
	// An unknown ability id can't lock anything.
	CHECK(MaySelect(NetMode::STANDALONE, Started(static_cast<AbilityId>(99), 0), specs, 1'000));
}

TEST_CASE("An ability record and the overlay slots round-trip")
{
	AbilityRecord record = Started(POWER_UP, 0x0102030405060708ll);
	record.parameter     = 7;
	record.seed          = 0xDEADBEEF;
	record.key           = PredictionKey{static_cast<ClientId>(7), 44};
	AbilityRecord decoded;
	REQUIRE(Decode(Encode(record), decoded));
	CHECK(decoded == record);

	OverlayAbilities overlays;
	overlays.slots[1] = record;
	OverlayAbilities decodedOverlays;
	REQUIRE(Decode(Encode(overlays), decodedOverlays));
	CHECK(decodedOverlays == overlays);
	CHECK(decodedOverlays.slots[0] == AbilityRecord{});
}

#include "Engine/Net/Core/NetState.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace StateTestTypes
{
// Laps of a race, 0 to 10, changed by adding.
struct Laps
{
	int count = 0;
	bool operator==(const Laps&) const = default;
};

struct AddLaps
{
	int amount = 0;
};

struct LapRules
{
	static RejectReason Validate(const Laps& current, const AddLaps& request)
	{
		return current.count + request.amount > 10 ? RejectReason::INVALID_VALUE : RejectReason::NONE;
	}
	static void Apply(Laps& value, const AddLaps& request)
	{
		value.count += request.amount;
	}
};
}  // namespace StateTestTypes

using namespace StateTestTypes;
using LapState = PredictedState<Laps, AddLaps, LapRules>;
using Change   = LapState::Change;

static_assert(StateRules<LapRules, Laps, AddLaps>);

static RequestId Id(uint32_t sequence)
{
	return RequestId{static_cast<ClientId>(7), sequence};
}

TEST_CASE("On the authority a request is confirmed in the frame it was made")
{
	LapState state;
	Change change = Change::NONE;
	CHECK(state.ApplyAsAuthority(AddLaps{3}, change) == RejectReason::NONE);
	CHECK(change == Change::CONFIRMED);
	CHECK(state.Confirmed().count == 3);
	CHECK(state.Predicted().count == 3);  // nothing is pending: both views agree
	CHECK(state.GetVersion() == 2);
}

TEST_CASE("An invalid request on the authority changes nothing")
{
	LapState state;
	Change change = Change::PREDICTED;
	CHECK(state.ApplyAsAuthority(AddLaps{11}, change) == RejectReason::INVALID_VALUE);
	CHECK(change == Change::NONE);
	CHECK(state.Confirmed().count == 0);
	CHECK(state.GetVersion() == 1);
}

TEST_CASE("A prediction shows at once and is confirmed with no flicker")
{
	LapState owner;
	LapState authority;
	Change change = Change::NONE;

	CHECK(owner.Predict(Id(1), AddLaps{2}, change) == RejectReason::NONE);
	CHECK(change == Change::PREDICTED);
	CHECK(owner.Predicted().count == 2);
	CHECK(owner.Confirmed().count == 0);
	CHECK(owner.GetPendingCount() == 1);

	authority.ApplyAsAuthority(AddLaps{2}, change);
	owner.OnAccepted(Id(1), authority.GetVersion());
	CHECK(owner.GetPendingCount() == 1);  // kept until the confirmed value of that version arrives
	// The delta arrives: what the owner sees does not change, so there is nothing to react to.
	CHECK(owner.OnConfirmed(authority.Confirmed(), authority.GetVersion()) == Change::NONE);
	CHECK(owner.GetPendingCount() == 0);
	CHECK(owner.Predicted().count == 2);
	CHECK(owner.Confirmed().count == 2);
}

TEST_CASE("A rejection rolls the prediction back")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{4}, change);
	CHECK(owner.Predicted().count == 4);

	CHECK(owner.OnRejected(Id(1)) == Change::ROLLED_BACK);
	CHECK(owner.Predicted().count == 0);
	CHECK(owner.GetPendingCount() == 0);
}

TEST_CASE("Rolling one request back keeps the others on top of the confirmed value")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{2}, change);
	owner.Predict(Id(2), AddLaps{3}, change);
	CHECK(owner.Predicted().count == 5);

	CHECK(owner.OnRejected(Id(1)) == Change::ROLLED_BACK);
	CHECK(owner.Predicted().count == 3);  // the second request still stands
	CHECK(owner.GetPendingCount() == 1);
}

TEST_CASE("Someone else's change arrives under what the owner has predicted")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{3}, change);
	// Another rider's request is confirmed first: 6 laps, version 2. Ours is still pending on top.
	CHECK(owner.OnConfirmed(Laps{6}, 2) == Change::CONFIRMED);
	CHECK(owner.Confirmed().count == 6);
	CHECK(owner.Predicted().count == 9);
}

TEST_CASE("A pending request that no longer validates drops out of the view but stays pending")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{5}, change);
	// The confirmed value moves to 8, so adding 5 would pass 10: the owner's view falls back to the confirmed value
	// until the authority answers.
	CHECK(owner.OnConfirmed(Laps{8}, 2) == Change::CONFIRMED);
	CHECK(owner.Predicted().count == 8);
	CHECK(owner.GetPendingCount() == 1);
	CHECK(owner.OnRejected(Id(1)) == Change::NONE);  // nothing left to roll back in what is shown
	CHECK(owner.GetPendingCount() == 0);
}

TEST_CASE("A prediction the owner would reject itself is refused without being sent")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{9}, change);
	CHECK(owner.Predict(Id(2), AddLaps{3}, change) == RejectReason::INVALID_VALUE);
	CHECK(change == Change::NONE);
	CHECK(owner.GetPendingCount() == 1);
	CHECK(owner.Predicted().count == 9);
}

TEST_CASE("Rejecting a request that is no longer pending changes nothing")
{
	LapState owner;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{1}, change);
	CHECK(owner.OnRejected(Id(99)) == Change::NONE);
	CHECK(owner.GetPendingCount() == 1);
	CHECK(owner.Predicted().count == 1);
}

TEST_CASE("Two accepted predictions retire in order as their versions arrive")
{
	LapState owner;
	LapState authority;
	Change change = Change::NONE;
	owner.Predict(Id(1), AddLaps{1}, change);
	owner.Predict(Id(2), AddLaps{1}, change);

	authority.ApplyAsAuthority(AddLaps{1}, change);
	const uint32_t first = authority.GetVersion();
	authority.ApplyAsAuthority(AddLaps{1}, change);
	const uint32_t second = authority.GetVersion();
	owner.OnAccepted(Id(1), first);
	owner.OnAccepted(Id(2), second);

	// The first delta (count 1) arrives: request 2 is still pending on top, so the owner still sees 2.
	CHECK(owner.OnConfirmed(Laps{1}, first) == Change::NONE);
	CHECK(owner.Predicted().count == 2);
	CHECK(owner.GetPendingCount() == 1);
	CHECK(owner.OnConfirmed(Laps{2}, second) == Change::NONE);
	CHECK(owner.Predicted().count == 2);
	CHECK(owner.GetPendingCount() == 0);
}

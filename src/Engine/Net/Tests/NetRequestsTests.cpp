#include <vector>

#include "Engine/Net/Core/NetRequests.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace RequestTestTypes
{
struct ChangeLaps
{
	static constexpr uint16_t TYPE_ID              = 3;
	static constexpr RequestCategory CATEGORY      = RequestCategory::SETTINGS;
	static constexpr uint16_t PER_MINUTE           = 30;
	uint16_t laps = 1;

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(laps);
	}
};

struct Snapshot
{
	template <typename Stream>
	void Serialise(Stream&)
	{
	}
};
}  // namespace RequestTestTypes

STRUKTUR_NET_KNOWLEDGE(RequestTestTypes::ChangeLaps, PRIVATE_OWNED)
STRUKTUR_NET_KNOWLEDGE(RequestTestTypes::Snapshot, REPLICATED)

using namespace RequestTestTypes;

static_assert(NetRequest<ChangeLaps>);
static_assert(!NetRequest<Snapshot>, "authoritative state can't be sent as a request");

static RequestId MakeId(uint16_t client, uint32_t sequence)
{
	return RequestId{static_cast<ClientId>(client), sequence};
}

TEST_CASE("A request header and its result round-trip")
{
	RequestHeader header;
	header.id              = MakeId(7, 42);
	header.typeId          = ChangeLaps::TYPE_ID;
	header.category        = ChangeLaps::CATEGORY;
	header.expectedVersion = 4;
	RequestHeader decodedHeader;
	REQUIRE(Decode(Encode(header), decodedHeader));
	CHECK(decodedHeader.id == header.id);
	CHECK(decodedHeader.typeId == 3);
	CHECK(decodedHeader.category == RequestCategory::SETTINGS);
	CHECK(decodedHeader.expectedVersion == 4);

	RequestResult result;
	result.id         = header.id;
	result.reason     = RejectReason::STALE_VERSION;
	result.newVersion = 5;
	RequestResult decodedResult;
	REQUIRE(Decode(Encode(result), decodedResult));
	CHECK(decodedResult.id == header.id);
	CHECK(decodedResult.reason == RejectReason::STALE_VERSION);
	CHECK_FALSE(decodedResult.IsAccepted());
	CHECK(RequestResult{}.IsAccepted());
}

TEST_CASE("A retried request gets its original answer from the dedupe window")
{
	RequestDedupe dedupe;
	const RequestId id = MakeId(7, 1);
	CHECK_FALSE(dedupe.FindAnswer(id).has_value());

	dedupe.Remember(RequestResult{id, RejectReason::NONE, 5});
	const std::optional<RequestResult> answer = dedupe.FindAnswer(id);
	REQUIRE(answer.has_value());
	CHECK(answer->IsAccepted());
	CHECK(answer->newVersion == 5);
	CHECK_FALSE(dedupe.FindAnswer(MakeId(7, 2)).has_value());
	CHECK_FALSE(dedupe.FindAnswer(MakeId(8, 1)).has_value());  // another client's request 1
}

TEST_CASE("The dedupe window forgets the oldest answers and calls older requests too old")
{
	RequestDedupe dedupe;
	for (uint32_t sequence = 1; sequence <= RequestDedupe::WINDOW + 10; ++sequence)
	{
		dedupe.Remember(RequestResult{MakeId(7, sequence), RejectReason::NONE, sequence});
	}
	CHECK_FALSE(dedupe.FindAnswer(MakeId(7, 1)).has_value());
	CHECK(dedupe.FindAnswer(MakeId(7, RequestDedupe::WINDOW + 10)).has_value());
	CHECK(dedupe.IsTooOld(MakeId(7, 1)));
	CHECK_FALSE(dedupe.IsTooOld(MakeId(7, RequestDedupe::WINDOW + 5)));

	// While the window is not full there is nothing too old to say.
	RequestDedupe fresh;
	fresh.Remember(RequestResult{MakeId(7, 10), RejectReason::NONE, 1});
	CHECK_FALSE(fresh.IsTooOld(MakeId(7, 1)));
}

TEST_CASE("The rate limiter lets a burst through, then refills with time")
{
	RateLimiter limiter(60);  // one a second
	int allowed = 0;
	for (int attempt = 0; attempt < 100; ++attempt)
	{
		allowed += limiter.TryTake(0.0) ? 1 : 0;
	}
	CHECK(allowed == 60);
	CHECK_FALSE(limiter.TryTake(0.5));  // half a token has come back
	CHECK(limiter.TryTake(1.0));        // a whole one has
	CHECK_FALSE(limiter.TryTake(1.0));
}

TEST_CASE("The bucket never holds more than a minute's worth")
{
	RateLimiter limiter(2);
	CHECK(limiter.TryTake(0.0));
	CHECK(limiter.TryTake(0.0));
	CHECK_FALSE(limiter.TryTake(0.0));
	// An hour later it holds 2, not 120.
	CHECK(limiter.TryTake(3600.0));
	CHECK(limiter.TryTake(3600.0));
	CHECK_FALSE(limiter.TryTake(3600.0));
}

TEST_CASE("A pending request is numbered, resent with the same id, and settled by its answer")
{
	PendingRequests pending(static_cast<ClientId>(7), {1.0, 3});
	RequestHeader header;
	header.typeId = ChangeLaps::TYPE_ID;
	const RequestId first  = pending.Add(header, Encode(ChangeLaps{3}), 0.0);
	const RequestId second = pending.Add(header, Encode(ChangeLaps{4}), 0.0);
	CHECK(first.client == static_cast<ClientId>(7));
	CHECK(second.sequence == first.sequence + 1);
	CHECK(pending.GetPendingCount() == 2);

	std::vector<RequestHeader> resend;
	std::vector<RequestResult> timedOut;
	pending.Update(0.5, resend, timedOut);  // not due yet
	CHECK(resend.empty());
	pending.Update(1.5, resend, timedOut);
	REQUIRE(resend.size() == 2);
	CHECK(resend[0].id == first);
	CHECK(resend[1].id == second);

	CHECK(pending.OnResult(RequestResult{first, RejectReason::NONE, 2}));
	CHECK(pending.GetPendingCount() == 1);
	CHECK_FALSE(pending.OnResult(RequestResult{first, RejectReason::NONE, 2}));  // a duplicate answer
	CHECK(timedOut.empty());
}

TEST_CASE("A request out of attempts times out locally")
{
	PendingRequests pending(static_cast<ClientId>(7), {1.0, 3});
	const RequestId id = pending.Add(RequestHeader{}, {}, 0.0);
	std::vector<RequestHeader> resend;
	std::vector<RequestResult> timedOut;
	pending.Update(1.0, resend, timedOut);  // attempt 2
	pending.Update(2.0, resend, timedOut);  // attempt 3
	CHECK(resend.size() == 2);
	CHECK(timedOut.empty());
	pending.Update(3.0, resend, timedOut);  // out of attempts
	REQUIRE(timedOut.size() == 1);
	CHECK(timedOut[0].id == id);
	CHECK(timedOut[0].reason == RejectReason::TIMED_OUT);
	CHECK(pending.GetPendingCount() == 0);
}

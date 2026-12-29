#pragma once

// Requests: the only way shared state changes (docs/networking/adr/0004).
//
//   a source (a player's behaviour, an AI's, a game mode, an ability) makes a request;
//   the authority validates it (phase, permission, expected version, values), applies it and answers Accept or Reject;
//   everyone sees the change as state.
//
// A request from a client carries a RequestId, is resent with the same id until answered or timed out, and is answered
// from RequestDedupe when it arrives twice. A request made on the authority is validated and applied in the same frame,
// which is how single player gets data that is solid at once.

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "Engine/Net/Core/NetKnowledge.h"
#include "Engine/Net/Core/NetSerialise.h"
#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Net
{
// Requests of one category are applied in the order sent (one reliable-ordered channel each); categories don't wait
// for each other.
enum class RequestCategory : uint8_t
{
	SESSION,   // join, leave, ready
	SETTINGS,  // event settings, workout and category selection (the host or an organiser)
	RESULTS,   // result submission
	PROFILE,   // what others can see about a rider
	GAMEPLAY,  // abilities, behaviour changes, game-mode requests
	COUNT,
};

enum class RejectReason : uint8_t
{
	NONE,
	MALFORMED,
	NOT_PERMITTED,
	WRONG_PHASE,    // for example, changing settings after the countdown
	STALE_VERSION,  // expectedVersion is not the current version: someone else changed it first
	INVALID_VALUE,
	RATE_LIMITED,
	SERVER_FULL,
	TIMED_OUT,      // raised locally by a client after the last retry
};

template <typename Type>
concept NetRequest = ClientSourced<Type> && Serialisable<Type> && requires {
	{ Type::TYPE_ID } -> std::convertible_to<uint16_t>;
	{ Type::CATEGORY } -> std::convertible_to<RequestCategory>;
	{ Type::PER_MINUTE } -> std::convertible_to<uint16_t>;  // rate limit per client
};

struct RequestHeader
{
	RequestId id;
	uint16_t typeId          = 0;
	RequestCategory category = RequestCategory::SESSION;
	uint32_t expectedVersion = 0;  // 0 = no version check (join, ready)

	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(id.client);
		stream.Value(id.sequence);
		stream.Value(typeId);
		stream.Value(category);
		stream.Value(expectedVersion);
	}
};

struct RequestResult
{
	RequestId id;
	RejectReason reason = RejectReason::NONE;  // NONE = accepted
	uint32_t newVersion = 0;                   // the version the accepted change produced

	bool IsAccepted() const
	{
		return reason == RejectReason::NONE;
	}
	template <typename Stream>
	void Serialise(Stream& stream)
	{
		stream.Value(id.client);
		stream.Value(id.sequence);
		stream.Value(reason);
		stream.Value(newVersion);
	}
};

// A value that only requests change. The version is what clients name in expectedVersion.
template <typename Type>
struct Versioned
{
	Type value{};
	uint32_t version = 1;
};

// Authority side, per client: the answers to the last WINDOW requests, so a retried request gets its original answer
// instead of being applied twice.
class RequestDedupe
{
public:
	static constexpr size_t WINDOW = 64;

	std::optional<RequestResult> FindAnswer(const RequestId& id) const;
	// Older than everything remembered: too old to know whether it was applied, so it is answered MALFORMED.
	bool IsTooOld(const RequestId& id) const;
	void Remember(const RequestResult& result);

private:
	std::deque<RequestResult> m_recent;
	uint32_t m_oldestSequence = 0;
};

// Authority side, per client and category: a token bucket. Starts full.
class RateLimiter
{
public:
	explicit RateLimiter(uint16_t perMinute);

	// `now` is in seconds and never goes backwards.
	bool TryTake(double now);

private:
	double m_perMinute;
	double m_tokens;
	double m_lastNow = 0.0;
};

// Client side: requests awaiting an answer. A resend carries the same header (and so the same id), so it is idempotent.
class PendingRequests
{
public:
	struct Policy
	{
		double retrySeconds = 1.0;
		int maxAttempts     = 5;
	};

	// Two constructors, not a `= {}` default: Clang rejects that while the class is still being declared.
	explicit PendingRequests(ClientId self) : PendingRequests(self, Policy{}) {}
	PendingRequests(ClientId self, Policy policy);

	// Numbers the request and starts waiting for its answer.
	RequestId Add(RequestHeader header, std::vector<uint8_t> body, double now);
	// The answer settles the request. False for an answer to something no longer pending (a duplicate).
	bool OnResult(const RequestResult& result);
	// Due resends go to `resend`; requests out of attempts become TIMED_OUT results in `timedOut`.
	void Update(double now, std::vector<RequestHeader>& resend, std::vector<RequestResult>& timedOut);
	size_t GetPendingCount() const;

private:
	struct Entry
	{
		RequestHeader header;
		std::vector<uint8_t> body;
		double lastSent;
		int attempts;
	};

	ClientId m_self;
	Policy m_policy;
	uint32_t m_sequence = 0;
	std::vector<Entry> m_entries;
};
}  // namespace Struktur::Net

#pragma once

// Authority-confirmed state with a predicted overlay (docs/networking/adr/0004).
//
//   confirmed   the value the authority last confirmed, replicated to everyone
//   pending     requests this machine made and the authority has not answered yet, in order
//   predicted   confirmed with every pending request applied on top - what the owner's game code reads
//
// One Rules type supplies Validate and Apply for a request. The same Apply runs on the owner (onto the overlay) and on
// the authority (onto the confirmed value), so a prediction that is accepted needs no correction. A rejection drops
// that request and rebuilds the overlay from the confirmed value: that rebuild is the rollback. Nothing else writes the
// state, and every call reports what a reader would now see (Change), so game code reacts to that, not by polling.
//
// On the authority - and in Standalone, where it is the only copy - ApplyAsAuthority validates and applies at once:
// the change is confirmed in the frame it was made.

#include <concepts>
#include <cstddef>
#include <vector>

#include "Engine/Net/Core/NetRequests.h"
#include "Engine/Net/Core/NetTypes.h"

namespace Struktur::Net
{
template <typename Rules, typename Value, typename Request>
concept StateRules = requires(Value& value, const Value& current, const Request& request) {
	{ Rules::Validate(current, request) } -> std::same_as<RejectReason>;
	{ Rules::Apply(value, request) } -> std::same_as<void>;
};

template <typename Value, typename Request, typename Rules>
    requires StateRules<Rules, Value, Request> && std::equality_comparable<Value>
class PredictedState
{
public:
	enum class Change : uint8_t
	{
		NONE,         // nothing a reader could see changed
		PREDICTED,    // the overlay changed because this machine predicted a request
		CONFIRMED,    // the confirmed value changed what readers see (someone else's change, or a correction)
		ROLLED_BACK,  // a rejected request was removed and what readers see changed
	};

	const Value& Confirmed() const
	{
		return m_confirmed;
	}
	const Value& Predicted() const
	{
		return m_predicted;
	}
	uint32_t GetVersion() const
	{
		return m_version;
	}
	size_t GetPendingCount() const
	{
		return m_pending.size();
	}

	// Owner: apply a request it is about to send. Refused locally (nothing changes, nothing is sent) when the same
	// validation would already reject it against the predicted value.
	RejectReason Predict(RequestId id, const Request& request, Change& change)
	{
		change                    = Change::NONE;
		const RejectReason reason = Rules::Validate(m_predicted, request);
		if (reason != RejectReason::NONE)
		{
			return reason;
		}
		m_pending.push_back({id, request, 0});
		Rules::Apply(m_predicted, request);
		change = Change::PREDICTED;
		return RejectReason::NONE;
	}

	// Owner: the authority accepted `id` and applied it in `version`. The entry stays until the confirmed value of that
	// version arrives, so the overlay never shows the change twice or drops it for a moment. That holds only if the
	// accept arrives BEFORE the confirmed value that contains the change: the authority sends the accept first, on the
	// same ordered channel as the state delta. A delta that overtook its accept would apply the pending request on top
	// of a value that already includes it until the accept came.
	void OnAccepted(RequestId id, uint32_t version)
	{
		for (Entry& entry : m_pending)
		{
			if (entry.id == id)
			{
				entry.appliedIn = version;
			}
		}
		DropApplied();
	}

	Change OnRejected(RequestId id)
	{
		for (size_t index = 0; index < m_pending.size(); ++index)
		{
			if (m_pending[index].id == id)
			{
				m_pending.erase(m_pending.begin() + static_cast<std::ptrdiff_t>(index));
				break;
			}
		}
		return Rebuild(Change::ROLLED_BACK);
	}

	// Everyone: a new confirmed value (a replicated delta or a full refresh).
	Change OnConfirmed(const Value& value, uint32_t version)
	{
		m_confirmed = value;
		m_version   = version;
		DropApplied();
		return Rebuild(Change::CONFIRMED);
	}

	// Authority: validate and apply in this frame. The result goes out as a replicated delta with the new version.
	RejectReason ApplyAsAuthority(const Request& request, Change& change)
	{
		change                    = Change::NONE;
		const RejectReason reason = Rules::Validate(m_confirmed, request);
		if (reason != RejectReason::NONE)
		{
			return reason;
		}
		Rules::Apply(m_confirmed, request);
		++m_version;
		change = Rebuild(Change::CONFIRMED);
		return RejectReason::NONE;
	}

private:
	struct Entry
	{
		RequestId id;
		Request request;
		uint32_t appliedIn = 0;  // 0 until accepted
	};

	void DropApplied()
	{
		size_t kept = 0;
		for (size_t index = 0; index < m_pending.size(); ++index)
		{
			const bool applied = m_pending[index].appliedIn != 0 && m_pending[index].appliedIn <= m_version;
			if (!applied)
			{
				m_pending[kept++] = m_pending[index];
			}
		}
		m_pending.resize(kept);
	}

	Change Rebuild(Change kind)
	{
		const Value before = m_predicted;
		m_predicted        = m_confirmed;
		for (const Entry& entry : m_pending)
		{
			if (Rules::Validate(m_predicted, entry.request) == RejectReason::NONE)
			{
				Rules::Apply(m_predicted, entry.request);
			}
		}
		return m_predicted == before ? Change::NONE : kind;
	}

	Value m_confirmed{};
	Value m_predicted{};
	uint32_t m_version = 1;
	std::vector<Entry> m_pending;
};
}  // namespace Struktur::Net

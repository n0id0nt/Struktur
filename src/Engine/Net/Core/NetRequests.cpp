#include "NetRequests.h"

#include <algorithm>
#include <utility>

namespace Struktur::Net
{
std::optional<RequestResult> RequestDedupe::FindAnswer(const RequestId& id) const
{
	for (const RequestResult& result : m_recent)
	{
		if (result.id == id)
		{
			return result;
		}
	}
	return std::nullopt;
}

bool RequestDedupe::IsTooOld(const RequestId& id) const
{
	return m_recent.size() == WINDOW && id.sequence < m_oldestSequence;
}

void RequestDedupe::Remember(const RequestResult& result)
{
	m_recent.push_back(result);
	if (m_recent.size() > WINDOW)
	{
		m_recent.pop_front();
	}
	m_oldestSequence = m_recent.front().id.sequence;
}

RateLimiter::RateLimiter(uint16_t perMinute) : m_perMinute(perMinute), m_tokens(perMinute)
{
}

bool RateLimiter::TryTake(double now)
{
	m_tokens  = std::min<double>(m_perMinute, m_tokens + (now - m_lastNow) * m_perMinute / 60.0);
	m_lastNow = now;
	if (m_tokens < 1.0)
	{
		return false;
	}
	m_tokens -= 1.0;
	return true;
}

PendingRequests::PendingRequests(ClientId self, Policy policy) : m_self(self), m_policy(policy)
{
}

RequestId PendingRequests::Add(RequestHeader header, std::vector<uint8_t> body, double now)
{
	header.id = RequestId{m_self, ++m_sequence};
	m_entries.push_back({header, std::move(body), now, 1});
	return header.id;
}

bool PendingRequests::OnResult(const RequestResult& result)
{
	for (size_t index = 0; index < m_entries.size(); ++index)
	{
		if (m_entries[index].header.id == result.id)
		{
			m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
			return true;
		}
	}
	return false;
}

void PendingRequests::Update(double now, std::vector<RequestHeader>& resend, std::vector<RequestResult>& timedOut)
{
	for (size_t index = 0; index < m_entries.size();)
	{
		Entry& entry = m_entries[index];
		if (now - entry.lastSent < m_policy.retrySeconds)
		{
			++index;
			continue;
		}
		if (entry.attempts >= m_policy.maxAttempts)
		{
			timedOut.push_back({entry.header.id, RejectReason::TIMED_OUT, 0});
			m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
			continue;
		}
		entry.lastSent = now;
		++entry.attempts;
		resend.push_back(entry.header);
		++index;
	}
}

size_t PendingRequests::GetPendingCount() const
{
	return m_entries.size();
}
}  // namespace Struktur::Net

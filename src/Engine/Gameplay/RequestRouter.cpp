#include "RequestRouter.h"

namespace Struktur::Gameplay
{
bool RequestRouter::Register(uint16_t typeId, Handler handler)
{
	for (const Entry& entry : m_entries)
	{
		if (entry.typeId == typeId)
		{
			return false;
		}
	}
	m_entries.push_back(Entry{typeId, handler});
	return true;
}

Net::RejectReason RequestRouter::Apply(const RequestContext& context, uint16_t typeId,
                                       const std::vector<uint8_t>& body) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.typeId == typeId)
		{
			return entry.handler(context, body);
		}
	}
	return Net::RejectReason::MALFORMED;
}

size_t RequestRouter::Drain(const RequestContext& context, Outbox& outbox,
                            std::vector<Net::RejectReason>* results) const
{
	size_t rejected = 0;
	// Applying a request may not add to this outbox: a request that causes another is made in a later frame.
	for (size_t index = 0; index < outbox.GetCount(); ++index)
	{
		const Net::RejectReason reason = Apply(context, outbox.GetType(index), outbox.GetBody(index));
		rejected += reason == Net::RejectReason::NONE ? 0 : 1;
		if (results != nullptr)
		{
			results->push_back(reason);
		}
	}
	outbox.Clear();
	return rejected;
}

size_t RequestRouter::GetCount() const
{
	return m_entries.size();
}
}  // namespace Struktur::Gameplay

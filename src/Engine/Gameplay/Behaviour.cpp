#include "Behaviour.h"

#include <utility>

namespace Struktur::Gameplay
{
size_t Outbox::GetCount() const
{
	return m_types.size();
}

uint16_t Outbox::GetType(size_t index) const
{
	return m_types[index];
}

const std::vector<uint8_t>& Outbox::GetBody(size_t index) const
{
	return m_bodies[index];
}

void Outbox::Clear()
{
	m_types.clear();
	m_bodies.clear();
}

void Outbox::Add(uint16_t typeId, std::vector<uint8_t> body)
{
	m_types.push_back(typeId);
	m_bodies.push_back(std::move(body));
}

bool BehaviourRegistry::Run(BehaviourId id, const ActorContext& context, Outbox& outbox) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.id == id)
		{
			entry.update(entry.user, context, outbox);
			return true;
		}
	}
	return false;
}

bool BehaviourRegistry::Contains(BehaviourId id) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.id == id)
		{
			return true;
		}
	}
	return false;
}

size_t BehaviourRegistry::GetCount() const
{
	return m_entries.size();
}

bool BehaviourRegistry::Add(BehaviourId id, UpdateFunction update, void* user)
{
	if (id == BehaviourId::NONE || update == nullptr || Contains(id))
	{
		return false;
	}
	m_entries.push_back(Entry{id, update, user});
	return true;
}
}  // namespace Struktur::Gameplay

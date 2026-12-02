#include "NetRoles.h"

namespace Struktur::Net
{
void NetEntityMap::Bind(NetId id, entt::entity entity)
{
	m_entities[id] = entity;
}

void NetEntityMap::Unbind(NetId id)
{
	m_entities.erase(id);
}

void NetEntityMap::Clear()
{
	m_entities.clear();
}

entt::entity NetEntityMap::Find(NetId id) const
{
	const auto found = m_entities.find(id);
	return found == m_entities.end() ? entt::entity{entt::null} : found->second;
}

size_t NetEntityMap::GetCount() const
{
	return m_entities.size();
}
}  // namespace Struktur::Net

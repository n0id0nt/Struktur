#include "Blackboard.h"

#include "Engine/Gameplay/Selector.h"

namespace Struktur::Gameplay
{
void BlackboardChanges::Add(entt::entity entity)
{
	m_actors.push_back(entity);
}

size_t BlackboardChanges::Mark(entt::registry& registry)
{
	const size_t waiting = m_actors.size();
	for (const entt::entity entity : m_actors)
	{
		if (registry.valid(entity))
		{
			MarkForSelection(registry, entity);
		}
	}
	m_actors.clear();
	return waiting;
}

const std::vector<entt::entity>& BlackboardChanges::GetActors() const
{
	return m_actors;
}
}  // namespace Struktur::Gameplay

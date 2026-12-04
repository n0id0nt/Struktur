#include "Selector.h"

#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"

namespace Struktur::Gameplay
{
bool SelectorRegistry::Register(SelectorId id, SelectFunction select)
{
	return Add(Entry{id, select, nullptr, nullptr});
}

bool SelectorRegistry::Register(SelectorId id, BoundSelectFunction select, void* user)
{
	return Add(Entry{id, nullptr, select, user});
}

BehaviourId SelectorRegistry::Select(SelectorId id, const ActorContext& context) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.id == id)
		{
			return entry.bound != nullptr ? entry.bound(entry.user, context) : entry.select(context);
		}
	}
	return BehaviourId::NONE;
}

bool SelectorRegistry::Contains(SelectorId id) const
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

size_t SelectorRegistry::GetCount() const
{
	return m_entries.size();
}

bool SelectorRegistry::Add(const Entry& entry)
{
	if (entry.id == SelectorId::NONE || (entry.select == nullptr && entry.bound == nullptr) || Contains(entry.id))
	{
		return false;
	}
	m_entries.push_back(entry);
	return true;
}

void MarkForSelection(entt::registry& registry, entt::entity entity)
{
	if (registry.all_of<BehaviourSelector>(entity))
	{
		registry.emplace_or_replace<SelectionNeeded>(entity);
	}
}

void MarkAllForSelection(entt::registry& registry)
{
	for (const entt::entity entity : registry.view<BehaviourSelector>())
	{
		registry.emplace_or_replace<SelectionNeeded>(entity);
	}
}

size_t RunSelectors(const SelectionContext& context)
{
	if (!Net::HasAuthority(context.mode))
	{
		return 0;
	}
	// Collected first: answering one changes which actors are marked.
	const auto marked = context.registry.view<Net::NetIdentity, BehaviourSelector, ActiveBehaviour, SelectionNeeded>();
	const std::vector<entt::entity> actors(marked.begin(), marked.end());

	const RequestContext authority{context.registry, context.actors, Net::ClientId::SERVER, context.now, nullptr};
	Outbox outbox;
	size_t changed = 0;
	for (const entt::entity entity : actors)
	{
		const AbilityState* ability = context.registry.try_get<AbilityState>(entity);
		if (ability != nullptr && !MaySelect(context.mode, ability->Confirmed(), context.abilities, context.now))
		{
			continue;  // still marked: it is asked again when the ability has ended
		}
		context.registry.remove<SelectionNeeded>(entity);

		ActorContext actor;
		actor.actor    = context.registry.get<Net::NetIdentity>(entity).id;
		actor.entity   = entity;
		actor.registry = &context.registry;
		actor.now      = context.now;
		const BehaviourId chosen =
		    context.selectors.Select(context.registry.get<BehaviourSelector>(entity).id, actor);
		if (chosen == BehaviourId::NONE || chosen == context.registry.get<ActiveBehaviour>(entity).id)
		{
			continue;
		}
		SetBehaviour request;
		request.actor     = actor.actor;
		request.behaviour = chosen;
		outbox.Send(request);
		if (context.router.Drain(authority, outbox) == 0)
		{
			++changed;
		}
	}
	return changed;
}
}  // namespace Struktur::Gameplay

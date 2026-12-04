#pragma once

// Behaviour selectors: what decides which behaviour an actor's controller runs (docs/networking/adr/0013).
//
// A selector reads an actor's state, blackboard and current ability and answers with a behaviour. It runs on the
// authority only, only for actors that something marked (SelectionNeeded), and not while a locking ability plays: the
// mark stays until the ability has ended. Its answer is applied with a SetBehaviour request, so every other machine
// reads the choice from ActiveBehaviour. Like a behaviour, a selector holds no data of its own.

#include <cstddef>
#include <vector>

#include "Engine/Gameplay/Ability.h"
#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "Engine/Net/Core/NetTypes.h"
#include "Engine/Net/Ecs/NetRoles.h"
#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
// Selector id -> code. NONE as an answer means "keep the behaviour it has".
class SelectorRegistry
{
public:
	using SelectFunction = BehaviourId (*)(const ActorContext& context);
	// For a selector that needs to find its code, such as a script: `user` is handed back on every call.
	using BoundSelectFunction = BehaviourId (*)(void* user, const ActorContext& context);

	// False if the id is NONE or already registered (the first registration stands).
	bool Register(SelectorId id, SelectFunction select);
	bool Register(SelectorId id, BoundSelectFunction select, void* user);

	// NONE if the id is not registered.
	BehaviourId Select(SelectorId id, const ActorContext& context) const;
	bool Contains(SelectorId id) const;
	size_t GetCount() const;

private:
	struct Entry
	{
		SelectorId id;
		SelectFunction select;
		BoundSelectFunction bound;
		void* user;
	};
	bool Add(const Entry& entry);

	std::vector<Entry> m_entries;
};

// Something the actor's selector may care about changed. Does nothing for an actor without a selector.
void MarkForSelection(entt::registry& registry, entt::entity entity);
// Something every selector may care about changed, such as the event's phase.
void MarkAllForSelection(entt::registry& registry);

struct SelectionContext
{
	entt::registry& registry;
	Net::NetEntityMap& actors;
	const SelectorRegistry& selectors;
	const AbilityRegistry& abilities;
	const RequestRouter& router;
	Net::NetMode mode;
	Net::ServerMicros now;
};

// Runs the selector of every marked actor that may be selected now. Returns how many behaviours changed.
size_t RunSelectors(const SelectionContext& context);
}  // namespace Struktur::Gameplay

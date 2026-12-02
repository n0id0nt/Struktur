#pragma once

#include <unordered_map>

#include "Engine/Net/Core/NetKnowledge.h"
#include "Engine/Net/Core/NetTypes.h"
#include "entt/entt.hpp"

namespace Struktur::Net
{
// A machine has one role per net entity:
//   ServerAuthority  the authoritative copy (every net entity, on the authority)
//   OwnerPredicted   the owner's own actor, simulated ahead of the authority
//   Replica          everyone else's: read-only, smoothed
// Entities with no NetIdentity (camera, HUD, scenery) are local. The roles are tag components, so a system's EnTT view
// decides what it may touch.

struct NetIdentity
{
	NetId id       = NetId::INVALID;
	ClientId owner = ClientId::SERVER;
};

struct ServerAuthority
{
};

struct OwnerPredicted
{
};

struct Replica
{
};

// On a local presentation entity (a rider's sprite, its crank animation): the simulation entity it draws.
struct PresentationOf
{
	NetId simulation = NetId::INVALID;
};

// Entities simulation may step: the authority's copies and the owner's predicted actor, never replicas.
template <typename... Components>
auto SimulationView(entt::registry& registry)
{
	return registry.view<NetIdentity, Components...>(entt::exclude<Replica>);
}

// Entities presentation smooths: replicas only.
template <typename... Components>
auto ReplicaView(entt::registry& registry)
{
	return registry.view<NetIdentity, Replica, Components...>();
}

// NetId -> entity on this machine. The only way from a packet to an entity.
class NetEntityMap
{
public:
	void Bind(NetId id, entt::entity entity);
	void Unbind(NetId id);
	// Forgets every binding (the world unloaded and its actors with it).
	void Clear();
	// entt::null when the id is not bound.
	entt::entity Find(NetId id) const;
	size_t GetCount() const;

private:
	std::unordered_map<NetId, entt::entity> m_entities;
};
}  // namespace Struktur::Net

STRUKTUR_NET_KNOWLEDGE(Struktur::Net::NetIdentity, REPLICATED)
STRUKTUR_NET_KNOWLEDGE(Struktur::Net::ServerAuthority, LOCAL)
STRUKTUR_NET_KNOWLEDGE(Struktur::Net::OwnerPredicted, LOCAL)
STRUKTUR_NET_KNOWLEDGE(Struktur::Net::Replica, LOCAL)
STRUKTUR_NET_KNOWLEDGE(Struktur::Net::PresentationOf, LOCAL)

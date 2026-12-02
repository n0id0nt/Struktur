#include "Engine/Net/Ecs/NetRoles.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace RoleTestTypes
{
struct Motion
{
	double progress = 0.0;
};
}  // namespace RoleTestTypes

STRUKTUR_NET_KNOWLEDGE(RoleTestTypes::Motion, PREDICTED)

using namespace RoleTestTypes;

static_assert(AllTagged<NetIdentity, ServerAuthority, OwnerPredicted, Replica, PresentationOf>());
static_assert(NetVisible<NetIdentity>, "the identity travels");
static_assert(!NetVisible<Replica>, "a role tag never does");

TEST_CASE("Simulation views skip replicas and replica views select only them")
{
	entt::registry registry;
	const entt::entity authority = registry.create();
	registry.emplace<NetIdentity>(authority, static_cast<NetId>(1), ClientId::SERVER);
	registry.emplace<ServerAuthority>(authority);
	registry.emplace<Motion>(authority);
	const entt::entity owned = registry.create();
	registry.emplace<NetIdentity>(owned, static_cast<NetId>(2), static_cast<ClientId>(7));
	registry.emplace<OwnerPredicted>(owned);
	registry.emplace<Motion>(owned);
	const entt::entity replica = registry.create();
	registry.emplace<NetIdentity>(replica, static_cast<NetId>(3), static_cast<ClientId>(8));
	registry.emplace<Replica>(replica);
	registry.emplace<Motion>(replica);

	int simulated         = 0;
	bool replicaSimulated = false;
	for (const entt::entity entity : SimulationView<Motion>(registry))
	{
		++simulated;
		replicaSimulated = replicaSimulated || entity == replica;
	}
	CHECK(simulated == 2);
	CHECK_FALSE(replicaSimulated);

	int replicas = 0;
	for (const entt::entity entity : ReplicaView<Motion>(registry))
	{
		++replicas;
		CHECK(entity == replica);
	}
	CHECK(replicas == 1);
}

TEST_CASE("The entity map is the way from a net id to an entity")
{
	entt::registry registry;
	NetEntityMap map;
	const entt::entity entity = registry.create();
	const NetId id            = static_cast<NetId>(17);

	CHECK(map.Find(id) == entt::entity{entt::null});
	map.Bind(id, entity);
	CHECK(map.Find(id) == entity);
	CHECK(map.GetCount() == 1);

	// Binding again replaces it.
	const entt::entity other = registry.create();
	map.Bind(id, other);
	CHECK(map.Find(id) == other);
	CHECK(map.GetCount() == 1);

	map.Unbind(id);
	CHECK(map.Find(id) == entt::entity{entt::null});
	CHECK(map.GetCount() == 0);
	map.Unbind(id);  // harmless

	map.Bind(id, entity);
	map.Bind(static_cast<NetId>(18), other);
	map.Clear();
	CHECK(map.GetCount() == 0);
	CHECK(map.Find(id) == entt::entity{entt::null});
}

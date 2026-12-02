#include <string>
#include <vector>

#include "Engine/Net/Ecs/KnowledgeTable.h"
#include "doctest.h"

using namespace Struktur::Net;

namespace TableTestTypes
{
struct Position
{
	float x = 0.0f;
};
struct Snapshot
{
	int tick = 0;
};
struct Forgotten
{
	int value = 0;
};
}  // namespace TableTestTypes

STRUKTUR_NET_KNOWLEDGE(TableTestTypes::Position, LOCAL)
STRUKTUR_NET_KNOWLEDGE(TableTestTypes::Snapshot, REPLICATED)

using namespace TableTestTypes;

static bool Mentions(const std::vector<std::string>& names, const char* part)
{
	for (const std::string& name : names)
	{
		if (name.find(part) != std::string::npos)
		{
			return true;
		}
	}
	return false;
}

TEST_CASE("The table answers with the class a type was registered with")
{
	KnowledgeTable table;
	table.RegisterAll<Position, Snapshot>();
	CHECK(table.GetCount() == 2);
	CHECK(table.Find(entt::type_hash<Position>::value()) == Knowledge::LOCAL);
	CHECK(table.Find(entt::type_hash<Snapshot>::value()) == Knowledge::REPLICATED);
	CHECK_FALSE(table.Find(entt::type_hash<Forgotten>::value()).has_value());
}

TEST_CASE("Registering a type twice keeps one entry")
{
	KnowledgeTable table;
	table.Register<Position>();
	table.Register<Position>();
	CHECK(table.GetCount() == 1);
}

TEST_CASE("The validator is quiet when every storage has a class")
{
	KnowledgeTable table;
	table.RegisterAll<Position, Snapshot>();
	entt::registry registry;
	const entt::entity entity = registry.create();
	registry.emplace<Position>(entity);
	registry.emplace<Snapshot>(entity);
	CHECK(FindUntaggedStorages(registry, table).empty());
}

TEST_CASE("The validator flags a storage nobody tagged")
{
	KnowledgeTable table;
	table.RegisterAll<Position, Snapshot>();
	entt::registry registry;
	const entt::entity entity = registry.create();
	registry.emplace<Position>(entity);
	registry.emplace<Forgotten>(entity);
	const std::vector<std::string> untagged = FindUntaggedStorages(registry, table);
	REQUIRE(untagged.size() == 1);
	CHECK(Mentions(untagged, "Forgotten"));
}

TEST_CASE("Asking for a storage is enough to be flagged, even with no entity in it")
{
	KnowledgeTable table;
	table.Register<Position>();
	entt::registry registry;
	registry.storage<Forgotten>();
	CHECK(Mentions(FindUntaggedStorages(registry, table), "Forgotten"));
}

TEST_CASE("An empty registry has nothing untagged")
{
	KnowledgeTable table;
	entt::registry registry;
	CHECK(FindUntaggedStorages(registry, table).empty());
}

TEST_CASE("The validator checks on its interval and names each untagged storage once")
{
	KnowledgeTable table;
	table.Register<Position>();
	KnowledgeValidator validator(table, 3);
	entt::registry registry;
	registry.emplace<Position>(registry.create());
	registry.storage<Forgotten>();

	// Frame 0 is checked, frames 1 and 2 are skipped, frame 3 is checked again.
	const std::vector<std::string> first = validator.Check(registry);
	REQUIRE(first.size() == 1);
	CHECK(Mentions(first, "Forgotten"));
	CHECK(validator.Check(registry).empty());
	CHECK(validator.Check(registry).empty());
	CHECK(validator.Check(registry).empty());  // checked, but already reported
	CHECK(validator.GetReportedCount() == 1);

	// A type that shows up later is reported when its check comes round.
	registry.storage<Snapshot>();
	CHECK(validator.Check(registry).empty());
	CHECK(validator.Check(registry).empty());
	const std::vector<std::string> later = validator.Check(registry);
	REQUIRE(later.size() == 1);
	CHECK(Mentions(later, "Snapshot"));
	CHECK(validator.GetReportedCount() == 2);
}

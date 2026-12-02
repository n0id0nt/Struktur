#pragma once

#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "Engine/Net/Core/NetKnowledge.h"
#include "entt/entt.hpp"

namespace Struktur::Net
{
// The knowledge class of every component type a game registers, looked up at run time. The compile-time tags
// (STRUKTUR_NET_KNOWLEDGE) cover every type a net API names; this table is what lets a debug build check the types no
// API names, by walking the registry's storages (see docs/networking/adr/0002).
class KnowledgeTable
{
public:
	template <Tagged Type>
	void Register()
	{
		Add(entt::type_hash<Type>::value(), KnowledgeOf<Type>::value, entt::type_name<Type>::value());
	}

	template <Tagged... Types>
	void RegisterAll()
	{
		(Register<Types>(), ...);
	}

	std::optional<Knowledge> Find(entt::id_type type) const;
	size_t GetCount() const;

private:
	void Add(entt::id_type type, Knowledge knowledge, std::string_view name);

	struct Entry
	{
		Knowledge knowledge = Knowledge::LOCAL;
		std::string name;
	};
	std::unordered_map<entt::id_type, Entry> m_entries;
};

// The name of every component storage in the registry whose type isn't in the table. A storage exists once any code has
// asked the registry for that component, so this finds a type that no net API, component list or system declaration
// ever named.
std::vector<std::string> FindUntaggedStorages(const entt::registry& registry, const KnowledgeTable& table);

// Runs the check from the frame loop in a debug build: every `intervalFrames` frames it walks the registry and returns
// the storages it has not reported before, so a type is named once, however long the game runs.
class KnowledgeValidator
{
public:
	explicit KnowledgeValidator(KnowledgeTable table, int intervalFrames = 120);

	// Call once a frame. Empty on the frames in between and when nothing new is untagged.
	std::vector<std::string> Check(const entt::registry& registry);
	size_t GetReportedCount() const;

private:
	KnowledgeTable m_table;
	int m_intervalFrames;
	int m_frame = 0;
	std::set<std::string> m_reported;
};

// Registers the engine libraries' own components and services that this build has (ecs, world2d, physics).
void RegisterEngineKnowledge(KnowledgeTable& table);
}  // namespace Struktur::Net

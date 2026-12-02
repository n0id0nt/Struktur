#include "KnowledgeTable.h"

#include <utility>

namespace Struktur::Net
{
std::optional<Knowledge> KnowledgeTable::Find(entt::id_type type) const
{
	const auto found = m_entries.find(type);
	if (found == m_entries.end())
	{
		return std::nullopt;
	}
	return found->second.knowledge;
}

size_t KnowledgeTable::GetCount() const
{
	return m_entries.size();
}

void KnowledgeTable::Add(entt::id_type type, Knowledge knowledge, std::string_view name)
{
	m_entries[type] = Entry{knowledge, std::string(name)};
}

std::vector<std::string> FindUntaggedStorages(const entt::registry& registry, const KnowledgeTable& table)
{
	std::vector<std::string> untagged;
	for (const auto [name, storage] : registry.storage())
	{
		if (!table.Find(storage.type().hash()).has_value())
		{
			untagged.push_back(std::string(storage.type().name()));
		}
	}
	return untagged;
}

KnowledgeValidator::KnowledgeValidator(KnowledgeTable table, int intervalFrames)
    : m_table(std::move(table)), m_intervalFrames(intervalFrames < 1 ? 1 : intervalFrames)
{
}

std::vector<std::string> KnowledgeValidator::Check(const entt::registry& registry)
{
	std::vector<std::string> fresh;
	if (m_frame++ % m_intervalFrames != 0)
	{
		return fresh;
	}
	for (const std::string& name : FindUntaggedStorages(registry, m_table))
	{
		if (m_reported.insert(name).second)
		{
			fresh.push_back(name);
		}
	}
	return fresh;
}

size_t KnowledgeValidator::GetReportedCount() const
{
	return m_reported.size();
}
}  // namespace Struktur::Net

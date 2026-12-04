#include "ScriptValues.h"

#include <utility>

namespace Struktur::Gameplay
{
bool ScriptValues::Register(ScriptSource source, std::string name, ReadFunction read)
{
	if (name.empty() || read == nullptr || Find(source, name) != nullptr)
	{
		return false;
	}
	m_entries.push_back(Entry{source, std::move(name), read});
	return true;
}

ScriptValues::ReadFunction ScriptValues::Find(ScriptSource source, std::string_view name) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.source == source && entry.name == name)
		{
			return entry.read;
		}
	}
	return nullptr;
}

size_t ScriptValues::GetCount() const
{
	return m_entries.size();
}
}  // namespace Struktur::Gameplay

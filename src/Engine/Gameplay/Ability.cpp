#include "Ability.h"

namespace Struktur::Gameplay
{
bool AbilityRegistry::Register(AbilityId id, const AbilitySpec& spec)
{
	if (id == AbilityId::NONE || Find(id) != nullptr)
	{
		return false;
	}
	m_entries.push_back(Entry{id, spec});
	return true;
}

const AbilitySpec* AbilityRegistry::Find(AbilityId id) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.id == id)
		{
			return &entry.spec;
		}
	}
	return nullptr;
}

size_t AbilityRegistry::GetCount() const
{
	return m_entries.size();
}

void AbilityRegistry::Clear()
{
	m_entries.clear();
}

AbilityRegistry& GetAbilityRegistry()
{
	static AbilityRegistry registry;
	return registry;
}

double AbilityElapsed(const AbilityRecord& record, Net::ServerMicros now)
{
	return static_cast<double>(now - record.startAt) / 1'000'000.0;
}

bool AbilityActive(const AbilityRecord& record, const AbilitySpec& spec, Net::ServerMicros now)
{
	if (record.ability == AbilityId::NONE)
	{
		return false;
	}
	const double elapsed = AbilityElapsed(record, now);
	return elapsed >= 0.0 && elapsed < spec.durationSeconds;
}

bool AbilityCooledDown(const AbilityRecord& record, const AbilitySpec& spec, Net::ServerMicros now)
{
	if (record.ability == AbilityId::NONE)
	{
		return true;
	}
	return AbilityElapsed(record, now) >= spec.durationSeconds + spec.cooldownSeconds;
}

bool MaySelect(Net::NetMode mode, const AbilityRecord& current, const AbilityRegistry& specs, Net::ServerMicros now)
{
	if (!Net::HasAuthority(mode))
	{
		return false;
	}
	const AbilitySpec* spec = specs.Find(current.ability);
	return spec == nullptr || !spec->locksBehaviour || !AbilityActive(current, *spec, now);
}
}  // namespace Struktur::Gameplay

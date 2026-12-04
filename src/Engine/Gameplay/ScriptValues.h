#pragma once

// What behaviour and selector scripts may read by name: State.get(actor, name) and Blackboard.get(actor, name). A game
// registers each value with the function that reads it from an actor's components. Free of Wren, so a game registers
// its values beside its components.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
enum class ScriptSource : uint8_t
{
	STATE,       // replicated or predicted state
	BLACKBOARD,  // local knowledge, built on this machine
};

// Nothing (the actor doesn't have it), a bool or a number.
using ScriptValue = std::variant<std::monostate, bool, double>;

class ScriptValues
{
public:
	using ReadFunction = ScriptValue (*)(const entt::registry& registry, entt::entity entity);

	// False if the name is already registered for that source (the first registration stands).
	bool Register(ScriptSource source, std::string name, ReadFunction read);
	// Null if nothing is registered by that name.
	ReadFunction Find(ScriptSource source, std::string_view name) const;
	size_t GetCount() const;

private:
	struct Entry
	{
		ScriptSource source;
		std::string name;
		ReadFunction read;
	};
	std::vector<Entry> m_entries;
};
}  // namespace Struktur::Gameplay

#pragma once

// Knowledge classes: every component, request and stream type a game shares declares exactly one. The primary template
// has no `value`, so any net API that names an untagged type fails to compile.
//
// What C++ can and cannot enforce: a static_assert fires only where a type is named. EnTT's registry.emplace<T> has no
// hook, so "untagged fails to compile" is enforced at
//   - every net API (replication registration, request and stream sends), through the concepts below,
//   - each library's component list, through AllTagged<...>, and
//   - SystemAccess declarations (Read<T>/Write<T> require Tagged<T> once the net library is in),
// and, for types none of those name, by a debug-build validator that walks the registry's storages
// (entt::registry::storage()) and asserts each type id has a class. See docs/networking/adr/0002.

#include <concepts>
#include <cstdint>

namespace Struktur::Net
{
enum class Knowledge : uint8_t
{
	LOCAL,          // never leaves the machine (camera, HUD, scenery, particles, device details, recordings)
	BLACKBOARD,     // local, derived from state by blackboard jobs at the end of a frame, read the next frame
	PRIVATE_OWNED,  // the owner is the source and the authority validates a permitted subset (requests, input streams)
	REPLICATED,     // authoritative state, changed only by requests the authority confirms
	PREDICTED,      // authoritative state the owner may predict: the confirmed value plus a predicted overlay
	IMMUTABLE,      // sent once at join and content-hashed (map, rules, workout definition)
};

// Deliberately empty: tag a type with STRUKTUR_NET_KNOWLEDGE.
template <typename Type>
struct KnowledgeOf
{
};

template <typename Type>
concept Tagged = requires {
	{ KnowledgeOf<Type>::value } -> std::convertible_to<Knowledge>;
};

template <Tagged Type>
inline constexpr Knowledge KNOWLEDGE_OF = KnowledgeOf<Type>::value;

// May appear in a packet at all.
template <typename Type>
concept NetVisible = Tagged<Type> && KnowledgeOf<Type>::value != Knowledge::LOCAL &&
                     KnowledgeOf<Type>::value != Knowledge::BLACKBOARD;

// Written only by the authority, by applying a request it validated.
template <typename Type>
concept ServerAuthored = Tagged<Type> && (KnowledgeOf<Type>::value == Knowledge::REPLICATED ||
                                          KnowledgeOf<Type>::value == Knowledge::PREDICTED ||
                                          KnowledgeOf<Type>::value == Knowledge::IMMUTABLE);

// Produced by the owner and sent to the authority.
template <typename Type>
concept ClientSourced = Tagged<Type> && KnowledgeOf<Type>::value == Knowledge::PRIVATE_OWNED;

template <typename... Types>
constexpr bool AllTagged()
{
	return (Tagged<Types> && ...);
}

const char* ToString(Knowledge knowledge);
}  // namespace Struktur::Net

// Use at global scope with a fully qualified type: STRUKTUR_NET_KNOWLEDGE(Struktur::Component::Banner, LOCAL)
// Tagging lives beside the type in new code. For existing types the tags can sit in one table header, so tagging needs
// no change to the type itself.
#define STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)                                                                         \
	namespace Struktur::Net                                                                                         \
	{                                                                                                               \
	template <>                                                                                                     \
	struct KnowledgeOf<TYPE>                                                                                        \
	{                                                                                                               \
		static constexpr Knowledge value = Knowledge::CLASS;                                                        \
	};                                                                                                              \
	}

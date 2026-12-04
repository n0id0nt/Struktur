#pragma once

// Behaviours: the stateless units an actor's controller runs, one at a time (docs/networking/adr/0013).
//
// A behaviour holds no data of its own. It reads the actor's state and blackboard and makes requests; everything it
// needs to remember lives in components. That is what lets any machine run the same behaviour after a rollback, a host
// migration or a change of controller. In C++ it is an empty type, checked when it is registered; in Wren it is a class
// with no fields, checked when it loads.

#include <concepts>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Net/Core/NetRequests.h"
#include "Engine/Net/Core/NetSerialise.h"
#include "Engine/Net/Core/NetTypes.h"
#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
// Requests a behaviour (or a game mode, or an ability) wants made this frame, in order. The request system drains it:
// the authority validates and applies each in the same frame, an owner predicts it and sends it.
class Outbox
{
public:
	template <Net::NetRequest Request>
	void Send(const Request& request)
	{
		Add(Request::TYPE_ID, Net::Encode(request));
	}

	size_t GetCount() const;
	uint16_t GetType(size_t index) const;
	const std::vector<uint8_t>& GetBody(size_t index) const;
	void Clear();

private:
	void Add(uint16_t typeId, std::vector<uint8_t> body);

	std::vector<uint16_t> m_types;
	std::vector<std::vector<uint8_t>> m_bodies;
};

// What a behaviour sees: its actor, the server time and read-only access to everything the actor holds. It never gets a
// way to change state directly; changes go out as requests.
struct ActorContext
{
	Net::NetId actor = Net::NetId::INVALID;
	entt::entity entity{entt::null};
	const entt::registry* registry = nullptr;
	Net::ServerMicros now          = 0;
};

// A C++ behaviour: an empty type with an id and a const Update.
template <typename Type>
concept Behaviour = std::is_empty_v<Type> && requires(const Type behaviour, const ActorContext& context, Outbox& outbox) {
	{ Type::ID } -> std::convertible_to<BehaviourId>;
	{ behaviour.Update(context, outbox) } -> std::same_as<void>;
};

// Behaviour id -> code. A behaviour is stateless, so a function pointer is the whole of it.
class BehaviourRegistry
{
public:
	// `user` is what the behaviour was registered with: null for a C++ behaviour.
	using UpdateFunction = void (*)(void* user, const ActorContext&, Outbox&);

	// False if the id is NONE or already registered (the first registration stands).
	template <Behaviour Type>
	bool Register()
	{
		return Add(Type::ID, &CallUpdate<Type>, nullptr);
	}

	// A behaviour that needs to find its code, such as a script (GameplayScripts.h). `user` is handed back on every
	// call and must outlive the registry's use of it; it is not a place for the behaviour to keep data.
	bool Register(BehaviourId id, UpdateFunction update, void* user)
	{
		return Add(id, update, user);
	}

	// Runs the behaviour; false if the id is not registered.
	bool Run(BehaviourId id, const ActorContext& context, Outbox& outbox) const;
	bool Contains(BehaviourId id) const;
	size_t GetCount() const;

private:
	template <Behaviour Type>
	static void CallUpdate(void*, const ActorContext& context, Outbox& outbox)
	{
		const Type behaviour{};
		behaviour.Update(context, outbox);
	}

	bool Add(BehaviourId id, UpdateFunction update, void* user);

	struct Entry
	{
		BehaviourId id;
		UpdateFunction update;
		void* user;
	};
	std::vector<Entry> m_entries;
};
}  // namespace Struktur::Gameplay

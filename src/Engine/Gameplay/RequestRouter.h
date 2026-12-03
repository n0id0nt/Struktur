#pragma once

// The request system's core: takes the requests in an Outbox and applies each to the actors in a registry, on the
// authority, in order (docs/networking/adr/0004). A request is a type id and the bytes of its body, so the same router
// serves requests made on this machine and, later, the ones that arrive over a transport.

#include <cstdint>
#include <vector>

#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Net/Core/NetRequests.h"
#include "Engine/Net/Core/NetTypes.h"
#include "Engine/Net/Ecs/NetRoles.h"
#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
// What a request changed, for the layer that turns changes into events (the bus's netStateChanged and the like).
struct StateChange
{
	enum class Kind : uint8_t
	{
		CONFIRMED,    // authoritative state changed
		PREDICTED,    // the owner's overlay changed
		ROLLED_BACK,  // a prediction was undone
	};
	Net::NetId actor    = Net::NetId::INVALID;
	uint16_t requestType = 0;
	Kind kind           = Kind::CONFIRMED;
};

// What a handler works with. `client` is the machine that made the request (SERVER for the authority's own: game modes,
// AI behaviours, the selector, and everything in single player).
struct RequestContext
{
	entt::registry& registry;
	Net::NetEntityMap& actors;
	Net::ClientId client;
	Net::ServerMicros now;
	std::vector<StateChange>* changes = nullptr;  // optional: filled with what the request changed
};

class RequestRouter
{
public:
	using Handler = Net::RejectReason (*)(const RequestContext& context, const std::vector<uint8_t>& body);

	// False if the type id is already registered (the first registration stands).
	bool Register(uint16_t typeId, Handler handler);

	// Registers a typed handler: the body is decoded first, and a body that doesn't decode is MALFORMED.
	template <Net::NetRequest Request, Net::RejectReason (*Function)(const RequestContext&, const Request&)>
	bool Register()
	{
		return Register(Request::TYPE_ID, &DecodeAndCall<Request, Function>);
	}

	// A type id nobody registered is MALFORMED.
	Net::RejectReason Apply(const RequestContext& context, uint16_t typeId, const std::vector<uint8_t>& body) const;

	// Applies every request in the outbox in order, then empties it. Returns how many were not accepted; each
	// request's answer goes to `results` when it is given.
	size_t Drain(const RequestContext& context, Outbox& outbox, std::vector<Net::RejectReason>* results = nullptr) const;

	size_t GetCount() const;

private:
	template <Net::NetRequest Request, Net::RejectReason (*Function)(const RequestContext&, const Request&)>
	static Net::RejectReason DecodeAndCall(const RequestContext& context, const std::vector<uint8_t>& body)
	{
		Request request;
		if (!Net::Decode(body, request))
		{
			return Net::RejectReason::MALFORMED;
		}
		return Function(context, request);
	}

	struct Entry
	{
		uint16_t typeId;
		Handler handler;
	};
	std::vector<Entry> m_entries;
};

// The engine's own requests: ActivateAbility, SetBehaviour and SetPhase.
void RegisterGameplayHandlers(RequestRouter& router);
}  // namespace Struktur::Gameplay

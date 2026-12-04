// The "gameplay" module: what a behaviour or selector script reads and asks for (Engine/Gameplay/GameplayScripts.h).
// Actors are named by net id. Nothing here changes state: Request puts a request in the behaviour's outbox.

#include <cmath>
#include <string>
#include <variant>

#include "Engine/Gameplay/Ability.h"
#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/GameplayScripts.h"
#include "Engine/Net/Ecs/NetRoles.h"
#include "Engine/Scripting/WrenBindingRegistry.h"

namespace Struktur::Wren
{
static void Fail(WrenVM* vm, const std::string& message)
{
	wrenEnsureSlots(vm, 1);
	wrenSetSlotString(vm, 0, message.c_str());
	wrenAbortFiber(vm, 0);
}

// The call under way, or null after aborting the fiber.
static const Gameplay::ScriptCall* RequireCall(WrenVM* vm)
{
	const Gameplay::ScriptCall* call = Gameplay::GetScriptCall();
	if (call == nullptr)
	{
		Fail(vm, "The gameplay module is only usable inside a behaviour's update or a selector's select.");
	}
	return call;
}

static bool ReadWholeNumber(WrenVM* vm, int slot, double highest, double& value)
{
	value = wrenGetSlotType(vm, slot) == WREN_TYPE_NUM ? wrenGetSlotDouble(vm, slot) : -1.0;
	if (value < 0.0 || value > highest || value != std::floor(value))
	{
		Fail(vm, "Expected a whole number.");
		return false;
	}
	return true;
}

// The entity of the actor in slot 1, which may be null (no such actor). False after aborting the fiber.
static bool ReadActor(WrenVM* vm, const Gameplay::ScriptCall& call, Net::NetId& id, entt::entity& entity)
{
	double number = 0.0;
	if (!ReadWholeNumber(vm, 1, 4294967295.0, number))
	{
		return false;
	}
	id     = static_cast<Net::NetId>(static_cast<uint32_t>(number));
	entity = entt::null;
	if (id == call.context->actor)
	{
		entity = call.context->entity;
		return true;
	}
	for (const auto [other, identity] : call.context->registry->view<const Net::NetIdentity>().each())
	{
		if (identity.id == id)
		{
			entity = other;
			break;
		}
	}
	return true;
}

static void ReadValue(WrenVM* vm, Gameplay::ScriptSource source)
{
	const Gameplay::ScriptCall* call = RequireCall(vm);
	Net::NetId id                    = Net::NetId::INVALID;
	entt::entity entity              = entt::null;
	if (call == nullptr || !ReadActor(vm, *call, id, entity))
	{
		return;
	}
	if (wrenGetSlotType(vm, 2) != WREN_TYPE_STRING)
	{
		Fail(vm, "Expected the name of a value.");
		return;
	}
	const std::string name                             = wrenGetSlotString(vm, 2);
	const Gameplay::ScriptValues::ReadFunction read = call->values->Find(source, name);
	if (read == nullptr)
	{
		Fail(vm, "No value is registered as '" + name + "'.");
		return;
	}
	const Gameplay::ScriptValue value =
	    entity == entt::entity{entt::null} ? Gameplay::ScriptValue{} : read(*call->context->registry, entity);
	if (const bool* flag = std::get_if<bool>(&value))
	{
		wrenSetSlotBool(vm, 0, *flag);
	}
	else if (const double* number = std::get_if<double>(&value))
	{
		wrenSetSlotDouble(vm, 0, *number);
	}
	else
	{
		wrenSetSlotNull(vm, 0);
	}
}

static void StateGet(WrenVM* vm)
{
	ReadValue(vm, Gameplay::ScriptSource::STATE);
}

static void BlackboardGet(WrenVM* vm)
{
	ReadValue(vm, Gameplay::ScriptSource::BLACKBOARD);
}

static void ControllerIsAi(WrenVM* vm)
{
	const Gameplay::ScriptCall* call = RequireCall(vm);
	Net::NetId id                    = Net::NetId::INVALID;
	entt::entity entity              = entt::null;
	if (call == nullptr || !ReadActor(vm, *call, id, entity))
	{
		return;
	}
	const Gameplay::Controller* controller =
	    entity == entt::entity{entt::null} ? nullptr : call->context->registry->try_get<Gameplay::Controller>(entity);
	wrenSetSlotBool(vm, 0, controller != nullptr && controller->by == Gameplay::ControlledBy::AI);
}

// The actor's ability record, or null if it plays no abilities. False after aborting the fiber.
static bool ReadAbility(WrenVM* vm, const Gameplay::ScriptCall*& call, const Gameplay::AbilityRecord*& record)
{
	call                = RequireCall(vm);
	Net::NetId id       = Net::NetId::INVALID;
	entt::entity entity = entt::null;
	if (call == nullptr || !ReadActor(vm, *call, id, entity))
	{
		return false;
	}
	const Gameplay::AbilityState* state =
	    entity == entt::entity{entt::null} ? nullptr : call->context->registry->try_get<Gameplay::AbilityState>(entity);
	record = state == nullptr ? nullptr : &state->Predicted();
	return true;
}

static void AbilityCurrent(WrenVM* vm)
{
	const Gameplay::ScriptCall* call      = nullptr;
	const Gameplay::AbilityRecord* record = nullptr;
	if (ReadAbility(vm, call, record))
	{
		wrenSetSlotDouble(vm, 0, record == nullptr ? 0.0 : static_cast<double>(static_cast<uint16_t>(record->ability)));
	}
}

static void AbilityIsActive(WrenVM* vm)
{
	const Gameplay::ScriptCall* call      = nullptr;
	const Gameplay::AbilityRecord* record = nullptr;
	if (ReadAbility(vm, call, record))
	{
		const Gameplay::AbilitySpec* spec =
		    record == nullptr ? nullptr : Gameplay::GetAbilityRegistry().Find(record->ability);
		wrenSetSlotBool(vm, 0, spec != nullptr && Gameplay::AbilityActive(*record, *spec, call->context->now));
	}
}

static void AbilityElapsedSeconds(WrenVM* vm)
{
	const Gameplay::ScriptCall* call      = nullptr;
	const Gameplay::AbilityRecord* record = nullptr;
	if (!ReadAbility(vm, call, record))
	{
		return;
	}
	if (record == nullptr || record->ability == Gameplay::AbilityId::NONE)
	{
		wrenSetSlotNull(vm, 0);
		return;
	}
	wrenSetSlotDouble(vm, 0, Gameplay::AbilityElapsed(*record, call->context->now));
}

static void RequestActivateAbility(WrenVM* vm)
{
	const Gameplay::ScriptCall* call = RequireCall(vm);
	if (call == nullptr)
	{
		return;
	}
	if (call->outbox == nullptr)
	{
		Fail(vm, "A selector only chooses a behaviour: it makes no requests.");
		return;
	}
	double actor     = 0.0;
	double ability   = 0.0;
	double parameter = 0.0;
	if (!ReadWholeNumber(vm, 1, 4294967295.0, actor) || !ReadWholeNumber(vm, 2, 65535.0, ability) ||
	    !ReadWholeNumber(vm, 3, 65535.0, parameter))
	{
		return;
	}
	Gameplay::ActivateAbility request;
	request.actor     = static_cast<Net::NetId>(static_cast<uint32_t>(actor));
	request.ability   = static_cast<Gameplay::AbilityId>(static_cast<uint16_t>(ability));
	request.parameter = static_cast<uint16_t>(parameter);
	request.startAt   = call->context->now;
	call->outbox->Send(request);
	wrenSetSlotNull(vm, 0);
}

static void ServerTimeSeconds(WrenVM* vm)
{
	if (const Gameplay::ScriptCall* call = RequireCall(vm))
	{
		wrenSetSlotDouble(vm, 0, static_cast<double>(call->context->now) / 1'000'000.0);
	}
}
}  // namespace Struktur::Wren

WREN_BINDING_MODULE(Gameplay)
{
	WREN_CLASS_STATIC(registry, "gameplay", "State", "get(_,_)", StateGet,
	                  "An actor's state value by name; null if the actor doesn't have it");
	WREN_CLASS_STATIC(registry, "gameplay", "Blackboard", "get(_,_)", BlackboardGet,
	                  "An actor's blackboard value by name; null if the actor doesn't have it");
	WREN_CLASS_STATIC(registry, "gameplay", "Controller", "isAi(_)", ControllerIsAi, "Whether an AI drives the actor");
	WREN_CLASS_STATIC(registry, "gameplay", "Ability", "current(_)", AbilityCurrent,
	                  "The id of the actor's last ability; 0 for none");
	WREN_CLASS_STATIC(registry, "gameplay", "Ability", "isActive(_)", AbilityIsActive,
	                  "Whether that ability is still playing");
	WREN_CLASS_STATIC(registry, "gameplay", "Ability", "elapsed(_)", AbilityElapsedSeconds,
	                  "Seconds since it started; null if there is none");
	WREN_CLASS_STATIC(registry, "gameplay", "Request", "activateAbility(_,_,_)", RequestActivateAbility,
	                  "Ask for the actor to play an ability (behaviours only): actor, ability, parameter");
	WREN_VARIABLE_READONLY(registry, "gameplay", "ServerTime", seconds, ServerTimeSeconds,
	                       "Seconds on the server clock");
}

#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "Engine/Gameplay/Selector.h"

namespace Struktur::Gameplay
{
// A request whose start time is in the future, or more than this far in the past, is started at the authority's own now.
static constexpr Net::ServerMicros ABILITY_START_TOLERANCE_MICROS = 250'000;

Net::RejectReason AbilityRules::Validate(const AbilityRecord& current, const ActivateAbility& request)
{
	const AbilitySpec* spec = GetAbilityRegistry().Find(request.ability);
	if (spec == nullptr || spec->overlay)
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	const AbilitySpec* playing = GetAbilityRegistry().Find(current.ability);
	if (playing != nullptr && playing->locksBehaviour && AbilityActive(current, *playing, request.startAt))
	{
		return Net::RejectReason::WRONG_PHASE;  // a locking ability is still playing
	}
	if (current.ability == request.ability && !AbilityCooledDown(current, *spec, request.startAt))
	{
		return Net::RejectReason::WRONG_PHASE;  // the same ability is cooling down
	}
	return Net::RejectReason::NONE;
}

void AbilityRules::Apply(AbilityRecord& record, const ActivateAbility& request)
{
	record.ability   = request.ability;
	record.startAt   = request.startAt;
	record.parameter = request.parameter;
	record.key       = request.key;
	// Anything random in the presentation comes from this, so every machine plays the same thing.
	record.seed = static_cast<uint32_t>(request.startAt) ^ (static_cast<uint32_t>(request.actor) * 2654435761u);
}

static void ReportChange(const RequestContext& context, Net::NetId actor, uint16_t requestType,
                         StateChange::Kind kind)
{
	if (context.changes != nullptr)
	{
		context.changes->push_back(StateChange{actor, requestType, kind});
	}
}

static Net::RejectReason HandleActivateAbility(const RequestContext& context, const ActivateAbility& request)
{
	const entt::entity entity = context.actors.Find(request.actor);
	if (entity == entt::entity{entt::null})
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	const Net::NetIdentity* identity = context.registry.try_get<Net::NetIdentity>(entity);
	AbilityState* state              = context.registry.try_get<AbilityState>(entity);
	if (identity == nullptr || state == nullptr)
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	// A player's actor takes requests from its owner; the authority's own requests may touch any actor.
	if (context.client != Net::ClientId::SERVER && identity->owner != context.client)
	{
		return Net::RejectReason::NOT_PERMITTED;
	}
	ActivateAbility accepted = request;
	if (accepted.startAt > context.now || context.now - accepted.startAt > ABILITY_START_TOLERANCE_MICROS)
	{
		accepted.startAt = context.now;
	}
	AbilityState::Change change = AbilityState::Change::NONE;
	const Net::RejectReason reason = state->ApplyAsAuthority(accepted, change);
	if (reason == Net::RejectReason::NONE && change != AbilityState::Change::NONE)
	{
		ReportChange(context, request.actor, ActivateAbility::TYPE_ID, StateChange::Kind::CONFIRMED);
		// Its selector is asked again, once a locking ability has ended.
		MarkForSelection(context.registry, entity);
	}
	return reason;
}

static Net::RejectReason HandleSetBehaviour(const RequestContext& context, const SetBehaviour& request)
{
	if (context.client != Net::ClientId::SERVER)
	{
		return Net::RejectReason::NOT_PERMITTED;  // only the authority's selector chooses a behaviour
	}
	const entt::entity entity = context.actors.Find(request.actor);
	if (entity == entt::entity{entt::null})
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	ActiveBehaviour* active = context.registry.try_get<ActiveBehaviour>(entity);
	if (active == nullptr)
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	if (active->id != request.behaviour)
	{
		active->id = request.behaviour;
		ReportChange(context, request.actor, SetBehaviour::TYPE_ID, StateChange::Kind::CONFIRMED);
	}
	return Net::RejectReason::NONE;
}

static Net::RejectReason HandleSetPhase(const RequestContext& context, const SetPhase& request)
{
	if (context.client != Net::ClientId::SERVER)
	{
		return Net::RejectReason::NOT_PERMITTED;  // only the authority's game mode moves the phase
	}
	const entt::entity entity = context.actors.Find(request.actor);
	if (entity == entt::entity{entt::null})
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	GameModeState* state = context.registry.try_get<GameModeState>(entity);
	if (state == nullptr || request.phase == 0)
	{
		return Net::RejectReason::INVALID_VALUE;
	}
	if (state->phase != request.phase)
	{
		state->phase          = request.phase;
		state->phaseStartedAt = context.now;
		ReportChange(context, request.actor, SetPhase::TYPE_ID, StateChange::Kind::CONFIRMED);
		MarkAllForSelection(context.registry);
	}
	return Net::RejectReason::NONE;
}

void RegisterGameplayHandlers(RequestRouter& router)
{
	router.Register<SetPhase, &HandleSetPhase>();
	router.Register<ActivateAbility, &HandleActivateAbility>();
	router.Register<SetBehaviour, &HandleSetBehaviour>();
}
}  // namespace Struktur::Gameplay

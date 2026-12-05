#include "Montage.h"

#include <algorithm>
#include <utility>

#include "Engine/Gameplay/Controller.h"
#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"

namespace Struktur::Gameplay
{
const char* ToString(MontageMomentKind kind)
{
	switch (kind)
	{
		case MontageMomentKind::STARTED:
			return "started";
		case MontageMomentKind::NOTIFY:
			return "notify";
		case MontageMomentKind::ENDED:
			return "ended";
		case MontageMomentKind::CUT:
			return "cut";
	}
	return "unknown";
}

static bool EarlierNotify(const MontageNotify& first, const MontageNotify& second)
{
	return first.seconds < second.seconds;
}

bool MontageRegistry::Register(AbilityId id, std::vector<MontageNotify> notifies, CodeFunction code)
{
	if (id == AbilityId::NONE || Find(id) != nullptr)
	{
		return false;
	}
	std::stable_sort(notifies.begin(), notifies.end(), &EarlierNotify);
	m_entries.push_back(Entry{id, std::move(notifies), code});
	return true;
}

const std::vector<MontageNotify>& MontageRegistry::GetNotifies(AbilityId id) const
{
	static const std::vector<MontageNotify> none;
	const Entry* entry = Find(id);
	return entry == nullptr ? none : entry->notifies;
}

MontageRegistry::CodeFunction MontageRegistry::GetCode(AbilityId id) const
{
	const Entry* entry = Find(id);
	return entry == nullptr ? nullptr : entry->code;
}

size_t MontageRegistry::GetCount() const
{
	return m_entries.size();
}

const MontageRegistry::Entry* MontageRegistry::Find(AbilityId id) const
{
	for (const Entry& entry : m_entries)
	{
		if (entry.id == id)
		{
			return &entry;
		}
	}
	return nullptr;
}

// Whether two records are the same start of the same ability. A confirmed record may move its predicted start time, so
// a prediction key, where there is one, decides.
static bool SameStart(const AbilityRecord& first, const AbilityRecord& second)
{
	if (first.ability != second.ability)
	{
		return false;
	}
	if (first.key.IsValid() || second.key.IsValid())
	{
		return first.key == second.key;
	}
	return first.startAt == second.startAt;
}

static void AddMoment(std::vector<MontageMoment>& moments, const MontageMoment& actor, const MontageSlot& slot,
                      MontageMomentKind kind, uint16_t notify = 0)
{
	MontageMoment moment = actor;
	moment.kind          = kind;
	moment.notify        = notify;
	moment.seconds       = slot.seconds;
	moment.record        = slot.record;
	moments.push_back(moment);
}

// Passes the notifies up to the slot's time, and ends the montage if that is its duration or more.
static void Advance(const MontageRun& run, const AbilitySpec& spec, MontageSlot& slot, const MontageMoment& actor,
                    std::vector<MontageMoment>& moments)
{
	const std::vector<MontageNotify>& notifies = run.montages.GetNotifies(slot.record.ability);
	while (slot.nextNotify < notifies.size() &&
	       notifies[slot.nextNotify].seconds <= std::min(slot.seconds, spec.durationSeconds))
	{
		AddMoment(moments, actor, slot, MontageMomentKind::NOTIFY, notifies[slot.nextNotify].id);
		++slot.nextNotify;
	}
	if (slot.seconds >= spec.durationSeconds)
	{
		AddMoment(moments, actor, slot, MontageMomentKind::ENDED);
		slot.playing  = false;
		slot.finished = true;
	}
}

// The slot's record is no longer the actor's: the montage either had run out by now or is cut short.
static void Leave(const MontageRun& run, MontageSlot& slot, const MontageMoment& actor,
                  std::vector<MontageMoment>& moments)
{
	if (!slot.playing)
	{
		return;
	}
	slot.seconds            = AbilityElapsed(slot.record, run.now);
	const AbilitySpec* spec = run.abilities.Find(slot.record.ability);
	if (spec != nullptr && slot.seconds >= spec->durationSeconds)
	{
		Advance(run, *spec, slot, actor, moments);
		return;
	}
	AddMoment(moments, actor, slot, MontageMomentKind::CUT);
	slot.playing = false;
}

static void PlaySlot(const MontageRun& run, const AbilityRecord& current, MontageSlot& slot, const MontageMoment& actor,
                     std::vector<MontageMoment>& moments)
{
	if (!SameStart(slot.record, current))
	{
		Leave(run, slot, actor, moments);
		slot        = MontageSlot{};
		slot.record = current;
	}
	slot.record             = current;
	const AbilitySpec* spec = run.abilities.Find(current.ability);
	if (spec == nullptr || slot.finished)
	{
		return;
	}
	const double seconds = AbilityElapsed(current, run.now);
	if (!slot.playing)
	{
		if (seconds < 0.0)
		{
			return;  // not started yet
		}
		if (seconds >= spec->durationSeconds + MONTAGE_LATE_SECONDS)
		{
			slot.finished = true;  // over before this machine heard of it
			return;
		}
		const std::vector<MontageNotify>& notifies = run.montages.GetNotifies(current.ability);
		while (slot.nextNotify < notifies.size() && notifies[slot.nextNotify].seconds < seconds - MONTAGE_LATE_SECONDS)
		{
			++slot.nextNotify;
		}
		slot.playing = true;
		slot.seconds = seconds;
		AddMoment(moments, actor, slot, MontageMomentKind::STARTED);
	}
	slot.seconds = seconds;
	Advance(run, *spec, slot, actor, moments);
}

// Runs the ability's code for one moment and applies what it asked for, as the actor's behaviour's requests are.
static void RunCode(const MontageRun& run, const MontageMoment& moment, Outbox& outbox)
{
	const MontageRegistry::CodeFunction code = run.montages.GetCode(moment.record.ability);
	if (code == nullptr || !run.registry.valid(moment.entity))
	{
		return;
	}
	const Net::NetIdentity* identity = run.registry.try_get<Net::NetIdentity>(moment.entity);
	const Controller* controller     = run.registry.try_get<Controller>(moment.entity);
	const bool controlled            = identity != nullptr && controller != nullptr &&
	                        RunsBehaviour(run.mode, controller->by, identity->owner == run.localPlayer);

	ActorContext context;
	context.actor    = moment.actor;
	context.entity   = moment.entity;
	context.registry = &run.registry;
	context.now      = run.now;
	outbox.Clear();
	code(context, moment, controlled ? &outbox : nullptr);
	if (!controlled || outbox.GetCount() == 0)
	{
		return;
	}
	const Net::ClientId client = controller->by == ControlledBy::AI ? Net::ClientId::SERVER : identity->owner;
	run.router.Drain(RequestContext{run.registry, run.actors, client, run.now, nullptr}, outbox);
}

void PlayMontages(const MontageRun& run, std::vector<MontageMoment>& moments)
{
	moments.clear();
	// Listed first: adding the playback component changes what a view would walk.
	const auto actors = run.registry.view<Net::NetIdentity, AbilityState>();
	const std::vector<entt::entity> entities(actors.begin(), actors.end());
	for (const entt::entity entity : entities)
	{
		MontagePlayback& playback = run.registry.get_or_emplace<MontagePlayback>(entity);
		MontageMoment actor;
		actor.actor  = run.registry.get<Net::NetIdentity>(entity).id;
		actor.entity = entity;
		actor.slot   = MONTAGE_FULL_BODY_SLOT;
		PlaySlot(run, run.registry.get<AbilityState>(entity).Predicted(), playback.slots[actor.slot], actor, moments);

		const OverlayAbilities* overlays = run.registry.try_get<OverlayAbilities>(entity);
		for (size_t index = 0; index < OverlayAbilities::SLOTS; ++index)
		{
			actor.slot = 1 + index;
			PlaySlot(run, overlays != nullptr ? overlays->slots[index] : AbilityRecord{}, playback.slots[actor.slot],
			         actor, moments);
		}
	}
	// After every montage has moved: what an ability asks for may change another's record.
	Outbox outbox;
	for (const MontageMoment& moment : moments)
	{
		RunCode(run, moment, outbox);
	}
}
}  // namespace Struktur::Gameplay

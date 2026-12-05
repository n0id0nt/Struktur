#pragma once

// Knowledge classes of the gameplay library's components (see docs/networking/adr/0002). The requests are tagged beside
// their definitions in GameplayRequests.h.
#include "Engine/Gameplay/Ability.h"
#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/Montage.h"
#include "Engine/Net/Core/NetKnowledge.h"
#include "Engine/Net/Ecs/NetRoles.h"

// The components of an actor that plays abilities and runs behaviours, with the net identity and role tags. Every one of
// them is state a late joiner needs, except the role tags, which each machine sets for itself.
#define GAMEPLAY_KNOWLEDGE_LIST(X)                       \
	X(Struktur::Gameplay::Controller, REPLICATED)        \
	X(Struktur::Gameplay::ActiveBehaviour, REPLICATED)   \
	X(Struktur::Gameplay::BehaviourSelector, REPLICATED) \
	X(Struktur::Gameplay::SelectionNeeded, LOCAL)        \
	X(Struktur::Gameplay::MontagePlayback, LOCAL)        \
	X(Struktur::Gameplay::GameModeState, REPLICATED)     \
	X(Struktur::Gameplay::OverlayAbilities, PREDICTED)   \
	X(Struktur::Gameplay::AbilityRecord, PREDICTED)

#define STRUKTUR_GAMEPLAY_KNOWLEDGE_ENTRY(TYPE, CLASS) STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)
GAMEPLAY_KNOWLEDGE_LIST(STRUKTUR_GAMEPLAY_KNOWLEDGE_ENTRY)

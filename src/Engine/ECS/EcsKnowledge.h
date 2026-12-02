#pragma once

// Knowledge classes of the ECS library's components. The engine shares no state by itself, so they are all local; a game
// that shares something tags its own types (see docs/networking/adr/0002).
#include "Engine/ECS/Component/Active.h"
#include "Engine/ECS/Component/Identifier.h"
#include "Engine/ECS/Component/Transform.h"
#include "Engine/ECS/SystemManager.h"
#include "Engine/Net/Core/NetKnowledge.h"
#ifdef STRUKTUR_WREN
	#include "Engine/ECS/Component/WrenScript.h"
#endif

#define ECS_KNOWLEDGE_LIST(X)                  \
	X(Struktur::Component::Active, LOCAL)      \
	X(Struktur::Component::Identifier, LOCAL)  \
	X(Struktur::Component::Transform, LOCAL)   \
	X(Struktur::Component::Parent, LOCAL)      \
	X(Struktur::Component::Children, LOCAL)    \
	X(Struktur::System::Inactive, LOCAL)       \
	X(Struktur::System::Frozen, LOCAL)

#define STRUKTUR_ECS_KNOWLEDGE_ENTRY(TYPE, CLASS) STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)
ECS_KNOWLEDGE_LIST(STRUKTUR_ECS_KNOWLEDGE_ENTRY)

#ifdef STRUKTUR_WREN
STRUKTUR_NET_KNOWLEDGE(Struktur::Component::WrenScript, LOCAL)
#endif

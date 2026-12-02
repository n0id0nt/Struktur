#pragma once

// Knowledge class of the physics library's component. Local: networked physics would need its own design.
#include "Engine/ECS/Component/PhysicsBody.h"
#include "Engine/Net/Core/NetKnowledge.h"

#define PHYSICS_KNOWLEDGE_LIST(X) X(Struktur::Component::PhysicsBody, LOCAL)

#define STRUKTUR_PHYSICS_KNOWLEDGE_ENTRY(TYPE, CLASS) STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)
PHYSICS_KNOWLEDGE_LIST(STRUKTUR_PHYSICS_KNOWLEDGE_ENTRY)

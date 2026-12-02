#include "Engine/Core/CoreKnowledge.h"
#include "Engine/ECS/EcsKnowledge.h"
#include "Engine/Net/Ecs/KnowledgeTable.h"
#ifdef STRUKTUR_WORLD2D
	#include "Engine/World/World2DKnowledge.h"
#endif
#ifdef STRUKTUR_PHYSICS
	#include "Engine/Physics/PhysicsKnowledge.h"
#endif

namespace Struktur::Net
{
#define STRUKTUR_REGISTER_ENTRY(TYPE, CLASS) table.Register<TYPE>();

void RegisterEngineKnowledge(KnowledgeTable& table)
{
	CORE_KNOWLEDGE_LIST(STRUKTUR_REGISTER_ENTRY)
	ECS_KNOWLEDGE_LIST(STRUKTUR_REGISTER_ENTRY)
#ifdef STRUKTUR_WREN
	table.Register<Component::WrenScript>();
#endif
#ifdef STRUKTUR_WORLD2D
	WORLD2D_KNOWLEDGE_LIST(STRUKTUR_REGISTER_ENTRY)
#endif
#ifdef STRUKTUR_PHYSICS
	PHYSICS_KNOWLEDGE_LIST(STRUKTUR_REGISTER_ENTRY)
#endif
}
}  // namespace Struktur::Net

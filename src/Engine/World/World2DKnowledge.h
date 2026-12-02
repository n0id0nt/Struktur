#pragma once

// Knowledge classes of the 2D world library's components. All local: a level, its sprites and its particles are drawn
// on each machine from state, never shared.
#include "Engine/ECS/Component/Camera.h"
#include "Engine/ECS/Component/Level.h"
#include "Engine/ECS/Component/LevelEntityInstance.h"
#include "Engine/ECS/Component/ParticleEmitter.h"
#include "Engine/ECS/Component/Shader.h"
#include "Engine/ECS/Component/Sprite.h"
#include "Engine/ECS/Component/SpriteAnimation.h"
#include "Engine/ECS/Component/TileMap.h"
#include "Engine/ECS/Component/World.h"
#include "Engine/Net/Core/NetKnowledge.h"

#define WORLD2D_KNOWLEDGE_LIST(X)                       \
	X(Struktur::Component::Camera, LOCAL)               \
	X(Struktur::Component::Level, LOCAL)                \
	X(Struktur::Component::LevelEntityInstance, LOCAL)  \
	X(Struktur::Component::ParticleEmitter, LOCAL)      \
	X(Struktur::Component::Shader, LOCAL)               \
	X(Struktur::Component::Sprite, LOCAL)               \
	X(Struktur::Component::SpriteAnimation, LOCAL)      \
	X(Struktur::Component::TileMap, LOCAL)              \
	X(Struktur::Component::World, LOCAL)

#define STRUKTUR_WORLD2D_KNOWLEDGE_ENTRY(TYPE, CLASS) STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)
WORLD2D_KNOWLEDGE_LIST(STRUKTUR_WORLD2D_KNOWLEDGE_ENTRY)

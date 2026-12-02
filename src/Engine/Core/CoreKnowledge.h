#pragma once

// Knowledge classes of the core library's services, which systems name in their access declarations (SystemAccess.h).
// A service is never shared, so it is local.
#include "Engine/Core/TimeSystem.h"
#include "Engine/Input/Input.h"
#include "Engine/Net/Core/NetKnowledge.h"

#define CORE_KNOWLEDGE_LIST(X)         \
	X(Struktur::Core::TimeSystem, LOCAL) \
	X(Struktur::Input::Input, LOCAL)

#define STRUKTUR_CORE_KNOWLEDGE_ENTRY(TYPE, CLASS) STRUKTUR_NET_KNOWLEDGE(TYPE, CLASS)
CORE_KNOWLEDGE_LIST(STRUKTUR_CORE_KNOWLEDGE_ENTRY)

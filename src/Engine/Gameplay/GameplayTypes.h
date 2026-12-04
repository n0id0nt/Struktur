#pragma once

#include <cstdint>

namespace Struktur::Gameplay
{
// What an actor's controller is running. A behaviour is a stateless unit registered by id, in C++ or Wren; 0 is none.
enum class BehaviourId : uint16_t
{
	NONE = 0,
};

// What decides which behaviour an actor runs (Selector.h), registered by id, in C++ or Wren; 0 is none.
enum class SelectorId : uint16_t
{
	NONE = 0,
};

// A kind of ability (a montage that is started by a request and recorded as state); 0 is none.
enum class AbilityId : uint16_t
{
	NONE = 0,
};
}  // namespace Struktur::Gameplay

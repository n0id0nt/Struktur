#include "NetKnowledge.h"

namespace Struktur::Net
{
const char* ToString(Knowledge knowledge)
{
	switch (knowledge)
	{
		case Knowledge::LOCAL:
			return "Local";
		case Knowledge::BLACKBOARD:
			return "Blackboard";
		case Knowledge::PRIVATE_OWNED:
			return "PrivateOwned";
		case Knowledge::REPLICATED:
			return "Replicated";
		case Knowledge::PREDICTED:
			return "Predicted";
		case Knowledge::IMMUTABLE:
			return "Immutable";
	}
	return "Unknown";
}
}  // namespace Struktur::Net

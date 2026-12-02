#include "NetTypes.h"

namespace Struktur::Net
{
const char* ToString(NetMode mode)
{
	switch (mode)
	{
		case NetMode::STANDALONE:
			return "Standalone";
		case NetMode::LISTEN_SERVER:
			return "ListenServer";
		case NetMode::DEDICATED_SERVER:
			return "DedicatedServer";
		case NetMode::CLIENT:
			return "Client";
	}
	return "Unknown";
}
}  // namespace Struktur::Net

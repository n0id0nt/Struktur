#pragma once

// A behaviour or selector script must hold no data of its own (docs/networking/adr/0013), or a machine that takes over
// an actor would be missing it. Wren would keep such data in static fields (`__name`), module variables (`var` outside
// every brace) or instance fields (`_name`), so a script with any of those is refused when it loads.
//
// This reads the module's source. It does not follow imports: a module a behaviour imports is not checked.

#include <string>
#include <string_view>

namespace Struktur::Gameplay
{
// Empty if the script holds no data, otherwise what was found and on which line.
std::string FindScriptData(std::string_view source);
}  // namespace Struktur::Gameplay

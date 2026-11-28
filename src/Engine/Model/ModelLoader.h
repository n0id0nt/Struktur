#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "Engine/Model/ModelData.h"

namespace Struktur::Model
{
// Reads a .glb held in memory. `path` is where it came from in the engine file system: texture URIs are relative to
// its folder. Returns false (and `error`) for anything that isn't a self-contained glTF 2.0 binary with triangles.
// The bounds cover the model's rest pose, whichever structure is kept. Touches no shared state, so it can run on job
// workers.
bool ParseModel(const uint8_t* data, size_t size, const std::string& path, ModelData& out, std::string& error,
                ModelStructure structure = ModelStructure::FLAT);

// `relative` resolved against the folder of `basePath`, with "." and ".." folded away (the engine file system rejects
// them). False if it would leave the root.
bool ResolveRelativePath(const std::string& basePath, const std::string& relative, std::string& out);
}  // namespace Struktur::Model

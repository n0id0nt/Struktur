#pragma once

#include <vector>

#include "Engine/Renderer/TileChunk.h"
#include "Engine/World/TileMap.h"
#include "glm/glm.hpp"

namespace Struktur
{
namespace Renderer
{
// Groups gridTiles into fixed-size spatial buckets and builds one static vertex/index buffer per bucket.
// worldOffset bakes the tilemap entity's world position into the chunk geometry once, up front - if the
// entity ever moves, the caller needs to rebuild the chunks (tilemaps are treated as static once placed).
// rowSorted buckets one tile row high instead of a square block, so each row can be y-sorted on its own.
std::vector<TileChunk> BuildTileChunks(const std::vector<World::TileMap::GridTile>& gridTiles, int tileSize,
                                       const glm::vec2& worldOffset, int textureWidth, int textureHeight,
                                       bool rowSorted = false);

// Destroys every chunk's GPU buffers and empties the list. SpriteRenderSystem calls it before a rebuild and when a
// TileMap component is removed. Only while bgfx is running.
void DestroyTileChunks(std::vector<TileChunk>& chunks);
}  // namespace Renderer
}  // namespace Struktur

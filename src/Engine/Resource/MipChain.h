#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// The chain of ever smaller copies of an RGBA8 picture that a GPU samples when the picture is drawn small. Pure: no
// GPU, so it can be tested and run on job workers.
namespace Struktur::Resource
{
// Levels down to 1x1; each is half the one above, rounded down and never under 1.
int MipLevelCount(int width, int height);
size_t MipChainBytes(int width, int height);

// Every level, largest first, tightly packed (what bgfx::createTexture2D takes for a texture with mips). Colour is
// averaged by alpha, so unseen pixels don't tint the edges of cut-outs. With `alphaCutoff` above 0 (the alpha below
// which a shader discards a pixel) each level's alpha is rescaled to keep the first level's share of passing pixels,
// so cut-outs don't thin away with distance.
std::vector<uint8_t> BuildMipChain(const uint8_t* pixels, int width, int height, float alphaCutoff);
}  // namespace Struktur::Resource

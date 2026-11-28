#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Struktur::Model
{
// GPU vertex of a static model (36 bytes). Positions are in metres, +Y up, in the model's own space.
struct ModelVertex
{
	float position[3];
	float normal[3];
	float uv[2];
	uint32_t abgr;  // vertex colour times the material's colour, as drawn (sRGB), red in the low byte
};

// A run of indices drawn with one texture.
struct ModelPart
{
	uint32_t firstIndex = 0;
	uint32_t indexCount = 0;
	std::string texture;  // path in the engine file system; empty = untextured (draw with white)
};

// One model file, flattened: every node's transform is applied to its vertices, and the triangles are grouped by
// texture.
struct ModelData
{
	std::vector<ModelVertex> vertices;
	std::vector<uint32_t> indices;
	std::vector<ModelPart> parts;
	float boundsMin[3] = {0.0f, 0.0f, 0.0f};
	float boundsMax[3] = {0.0f, 0.0f, 0.0f};
	std::string extras;  // the JSON of the first root node's "extras"; empty if it has none

	uint32_t TriangleCount() const
	{
		return static_cast<uint32_t>(indices.size() / 3);
	}
};
}  // namespace Struktur::Model

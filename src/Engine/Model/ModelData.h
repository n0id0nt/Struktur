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

// A run of indices drawn with one material's textures.
struct ModelPart
{
	uint32_t firstIndex = 0;
	uint32_t indexCount = 0;
	std::string texture;  // path in the engine file system; empty = untextured (draw with white)
	int node = -1;        // the node whose space the vertices are in; -1 = the model's (flattened)
	std::string emissive;  // the material's emissive texture (what glows); empty = nothing does
	float alphaCutoff = 0.0f;  // alphaMode MASK: pixels with less alpha than this are cut away; 0 = opaque
	bool doubleSided  = false;
};

// One node of a model loaded with its hierarchy.
struct ModelNode
{
	std::string name;
	int parent      = -1;  // always before this node in the list
	float local[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
	                   0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};  // to the parent's space, column-major
};

// One joint of a skinned model.
struct ModelJoint
{
	std::string name;
	int parent            = -1;                        // index among the joints
	float translation[3]  = {0.0f, 0.0f, 0.0f};        // the rest pose, relative to the parent
	float rotation[4]     = {0.0f, 0.0f, 0.0f, 1.0f};  // x, y, z, w
	float scale[3]        = {1.0f, 1.0f, 1.0f};
	float inverseBind[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
	                         0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};  // column-major
};

// A skinned vertex's joints and how much each moves it (the weights add up to 255).
struct ModelVertexSkin
{
	uint8_t joints[4];
	uint8_t weights[4];
};

// How a model's nodes are kept.
enum class ModelStructure : uint8_t
{
	FLAT,     // every node's transform applied to its vertices; one part per texture
	NODES,    // vertices stay in their node's space, so the nodes can be posed; parts per node and texture
	SKINNED,  // one skin: vertices in the bind pose, with their joints and weights, and the joints
};

// One model file, with its triangles grouped by texture (and by node when the nodes are kept).
struct ModelData
{
	std::vector<ModelVertex> vertices;
	std::vector<uint32_t> indices;
	std::vector<ModelPart> parts;
	std::vector<ModelNode> nodes;       // empty when flattened
	std::vector<ModelJoint> joints;     // SKINNED only
	std::vector<ModelVertexSkin> skin;  // SKINNED only: one per vertex
	float boundsMin[3] = {0.0f, 0.0f, 0.0f};
	float boundsMax[3] = {0.0f, 0.0f, 0.0f};
	std::string extras;  // the JSON of the first root node's "extras"; empty if it has none

	uint32_t TriangleCount() const
	{
		return static_cast<uint32_t>(indices.size() / 3);
	}
};
}  // namespace Struktur::Model

#pragma once

#include <bgfx/bgfx.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Engine/Model/ModelData.h"
#include "Engine/Resource/Pointers/ResourcePtr.h"
#include "Engine/Resource/TextureResource.h"

namespace Struktur
{
class GameContext;
}

namespace Struktur::Model
{
// One draw of a model: a range of its index buffer with one texture.
struct GpuPart
{
	uint32_t firstIndex         = 0;
	uint32_t indexCount         = 0;
	bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
	int node                    = -1;  // see ModelPart::node
	float alphaCutoff           = 0.0f;  // see ModelPart::alphaCutoff; its texture's mips keep this coverage
	bool doubleSided            = false;
	// Keeps the texture loaded in the resource manager (empty for untextured parts).
	Resource::ResourcePtr<Resource::TextureResource> resource;
	// What glows, black where nothing does; a game's shader adds as much of it as it likes.
	bgfx::TextureHandle emissive = BGFX_INVALID_HANDLE;
	Resource::ResourcePtr<Resource::TextureResource> emissiveResource;
};

// A model on the GPU. Vertices are ModelVertex (see Layout()).
struct GpuModel
{
	std::string path;
	bgfx::VertexBufferHandle vertices = BGFX_INVALID_HANDLE;
	bgfx::IndexBufferHandle indices   = BGFX_INVALID_HANDLE;
	std::vector<GpuPart> parts;
	std::vector<ModelNode> nodes;    // empty unless loaded with ModelStructure::NODES
	std::vector<ModelJoint> joints;  // ModelStructure::SKINNED: vertices are then SkinnedLayout()
	float boundsMin[3]     = {0.0f, 0.0f, 0.0f};
	float boundsMax[3]     = {0.0f, 0.0f, 0.0f};
	uint32_t vertexCount   = 0;
	uint32_t triangleCount = 0;
	std::string extras;

	// Height above the model's ground (y = 0); anything below it is roots or foundations.
	float Height() const
	{
		return boundsMax[1];
	}
	// The furthest the model reaches from its upright axis.
	float Radius() const;
};

// Loads .glb files through the engine file system, once each, and owns their buffers. Textures go through the resource
// manager, so models that share an atlas share one texture. Main thread only.
class ModelCache
{
public:
	ModelCache() = default;
	~ModelCache();

	ModelCache(const ModelCache&)            = delete;
	ModelCache& operator=(const ModelCache&) = delete;

	// Needs bgfx initialised.
	void Initialise();
	// Models loaded from here on take their textures with mipmaps (TextureResource::UseMipmaps). Off to start with.
	void SetTextureMipmaps(bool enabled)
	{
		m_textureMipmaps = enabled;
	}
	// Models loaded from here on take their mipmapped textures no larger than this (TextureResource::LimitSize); 0: whole.
	void SetTextureMaxSize(int maxPixels)
	{
		m_textureMaxSize = maxPixels;
	}
	// Releases every model and texture. Call before the resource manager and bgfx shut down.
	void Shutdown();

	// The model at `path`, loading it the first time; null (logged once) if it's missing or unusable. The pointer stays
	// valid until Shutdown. The same file can be loaded both flattened and with its nodes.
	const GpuModel* Load(GameContext& context, const std::string& path,
	                     ModelStructure structure = ModelStructure::FLAT);

	static const bgfx::VertexLayout& Layout();
	// ModelVertex followed by ModelVertexSkin (a_indices, a_weight).
	static const bgfx::VertexLayout& SkinnedLayout();

private:
	bool Upload(GameContext& context, const ModelData& data, GpuModel& model);

	std::unordered_map<std::string, std::unique_ptr<GpuModel>> m_models;  // null = failed to load
	bgfx::TextureHandle m_white = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle m_black = BGFX_INVALID_HANDLE;
	bool m_textureMipmaps       = false;
	int m_textureMaxSize        = 0;
};
}  // namespace Struktur::Model

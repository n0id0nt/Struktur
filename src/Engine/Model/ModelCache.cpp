#include "Engine/Model/ModelCache.h"

#include <algorithm>
#include <cmath>

#include "Debug/Assertions.h"
#include "Engine/Core/FileSystem.h"
#include "Engine/GameContext.h"
#include "Engine/Model/ModelLoader.h"
#include "Engine/Resource/ResourceManager.h"

namespace Struktur::Model
{
static bgfx::VertexLayout BuildModelLayout()
{
	bgfx::VertexLayout layout;
	layout.begin()
	    .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
	    .end();
	ASSERT_MSG(layout.getStride() == sizeof(ModelVertex), "ModelVertex layout mismatch");
	return layout;
}

const bgfx::VertexLayout& ModelCache::Layout()
{
	static const bgfx::VertexLayout layout = BuildModelLayout();
	return layout;
}

float GpuModel::Radius() const
{
	const float x = std::max(std::abs(boundsMin[0]), std::abs(boundsMax[0]));
	const float z = std::max(std::abs(boundsMin[2]), std::abs(boundsMax[2]));
	return std::sqrt(x * x + z * z);
}

ModelCache::~ModelCache()
{
	Shutdown();
}

void ModelCache::Initialise()
{
	if (bgfx::isValid(m_white))
	{
		return;
	}
	static const uint32_t white = 0xFFFFFFFFu;
	m_white =
	    bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_POINT, bgfx::copy(&white, 4));
}

static void DestroyModel(GpuModel& model)
{
	if (bgfx::isValid(model.vertices))
	{
		bgfx::destroy(model.vertices);
	}
	if (bgfx::isValid(model.indices))
	{
		bgfx::destroy(model.indices);
	}
	model.vertices = BGFX_INVALID_HANDLE;
	model.indices  = BGFX_INVALID_HANDLE;
}

void ModelCache::Shutdown()
{
	for (auto& [path, model] : m_models)
	{
		if (model)
		{
			DestroyModel(*model);
		}
	}
	m_models.clear();  // releases the textures
	if (bgfx::isValid(m_white))
	{
		bgfx::destroy(m_white);
	}
	m_white = BGFX_INVALID_HANDLE;
}

bool ModelCache::Upload(GameContext& context, const ModelData& data, GpuModel& model)
{
	for (const ModelPart& part : data.parts)
	{
		GpuPart gpu;
		gpu.firstIndex = part.firstIndex;
		gpu.indexCount = part.indexCount;
		gpu.texture    = m_white;
		if (!part.texture.empty())
		{
			if (!FileSystem::Exists(part.texture))
			{
				DEBUG_WARNING("Model %s: texture %s is missing", model.path.c_str(), part.texture.c_str());
				return false;
			}
			gpu.resource = context.GetResourceManager().GetTexture(context, part.texture);
			if (!gpu.resource || !gpu.resource.EnsureReady(context))
			{
				return false;
			}
			gpu.texture = gpu.resource->texture;
		}
		model.parts.push_back(std::move(gpu));
	}

	model.vertexCount   = static_cast<uint32_t>(data.vertices.size());
	model.triangleCount = data.TriangleCount();
	model.vertices      = bgfx::createVertexBuffer(
        bgfx::copy(data.vertices.data(), static_cast<uint32_t>(data.vertices.size() * sizeof(ModelVertex))), Layout());
	if (data.vertices.size() <= 0xFFFFu)
	{
		const bgfx::Memory* memory = bgfx::alloc(static_cast<uint32_t>(data.indices.size() * sizeof(uint16_t)));
		uint16_t* narrow           = reinterpret_cast<uint16_t*>(memory->data);
		for (size_t index = 0; index < data.indices.size(); ++index)
		{
			narrow[index] = static_cast<uint16_t>(data.indices[index]);
		}
		model.indices = bgfx::createIndexBuffer(memory);
	}
	else
	{
		model.indices =
		    bgfx::createIndexBuffer(bgfx::copy(data.indices.data(),
		                                       static_cast<uint32_t>(data.indices.size() * sizeof(uint32_t))),
		                            BGFX_BUFFER_INDEX32);
	}
	return bgfx::isValid(model.vertices) && bgfx::isValid(model.indices);
}

const GpuModel* ModelCache::Load(GameContext& context, const std::string& path)
{
	const auto found = m_models.find(path);
	if (found != m_models.end())
	{
		return found->second.get();
	}
	std::unique_ptr<GpuModel>& slot = m_models[path];  // stays null if anything below fails
	const auto bytes                = FileSystem::ReadBytes(path);
	if (!bytes)
	{
		DEBUG_WARNING("Model %s: %s", path.c_str(), bytes.errorMessage.c_str());
		return nullptr;
	}
	ModelData data;
	std::string error;
	if (!ParseModel(bytes.value.data(), bytes.value.size(), path, data, error))
	{
		DEBUG_WARNING("Model %s: %s", path.c_str(), error.c_str());
		return nullptr;
	}
	auto model    = std::make_unique<GpuModel>();
	model->path   = path;
	model->extras = data.extras;
	std::copy(data.boundsMin, data.boundsMin + 3, model->boundsMin);
	std::copy(data.boundsMax, data.boundsMax + 3, model->boundsMax);
	if (!Upload(context, data, *model))
	{
		DestroyModel(*model);
		return nullptr;
	}
	slot = std::move(model);
	return slot.get();
}
}  // namespace Struktur::Model

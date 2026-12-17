#pragma once

#include <string>

#include "Debug/Assertions.h"
#include "Engine/Resource/Pools/ResourcePool.h"
#include "Engine/Resource/Resource.h"

#ifdef EDITOR
#include <chrono>
#endif

namespace Struktur
{
class GameContext;
}

namespace Struktur
{
namespace Resource
{
// GPU-specific resource pool
template <typename T, typename KeyT = std::string>
class GpuResourcePool : public ResourcePool<T, KeyT>
{
	static_assert(std::is_base_of_v<GpuResource, T>, "GpuResourcePool requires GpuResource-derived types");

private:
	size_t m_maxGpuMemory;

public:
	GpuResourcePool(size_t maxGpuMemory = 512 * 1024 * 1024)  // Default 512MB
	    : m_maxGpuMemory(maxGpuMemory)
	{
	}

	~GpuResourcePool() override = default;

	bool EnsureResourceReady(GameContext& context, ResourceHandle handle) override
	{
		T* resource = this->Resolve(handle);
		if (!resource)
		{
			return false;
		}

		// First ensure disk loading
		if (!resource->isLoaded && !resource->LoadFromDisk(context))
		{
			return false;
		}

		// Then ensure GPU loading
		if (resource->IsGpuReady())
		{
			return true;
		}

		if (resource->NeedsGpuReload())
		{
			size_t requiredMemory = resource->GetGpuMemoryUsage();

			// Free GPU memory if needed
			if (GetGpuMemoryUsage() + requiredMemory > m_maxGpuMemory)
			{
				BREAK_MSG("The GPU's memory usage is full.");
				FreeUnusedGpuResources(requiredMemory);
			}

			// Load to GPU
#ifdef EDITOR
			auto uploadStart = std::chrono::steady_clock::now();
#endif
			bool uploaded = resource->LoadToGpu(context);
#ifdef EDITOR
			double uploadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - uploadStart).count();
#endif
			if (uploaded)
			{
				resource->gpuState = GpuResource::GpuState::LoadedToGpu;
				DEBUG_INFO("Loaded '%s' to GPU (%zu bytes)", resource->filePath, requiredMemory);
#ifdef EDITOR
				if (this->m_eventCallback)
				{
					// this->GetName(handle), not resource->filePath - see GetName's own comment (they can differ,
					// e.g. FontResource's filePath has the "_<size>" cache-key suffix stripped off).
					this->m_eventCallback(ResourceEventType::ReadyForUse, this->GetName(handle), requiredMemory,
					                      uploadSeconds);
				}
#endif
				return true;
			}
			else
			{
				BREAK_MSG("Failed to load '%s' to GPU", resource->filePath);
				return false;
			}
		}

		return false;
	}

	// Walks every loaded resource directly (packed, cache-friendly - see SparseSet) rather than a separately
	// maintained list of GPU-loaded pointers, which would go stale the moment any other resource in this pool
	// got erased and swap-and-pop relocated a live element.
	void FreeUnusedGpuResources(size_t neededMemory)
	{
		DEBUG_INFO("Freeing GPU memory (need %zu bytes)...", neededMemory);

		size_t freedMemory = 0;

		for (auto& entry : this->m_resources)
		{
			if (freedMemory >= neededMemory)
			{
				break;
			}

			T& resource = entry.resource;
			if (entry.refCount == 1 && resource.gpuState == GpuResource::GpuState::LoadedToGpu)
			{
				size_t memoryFreed = resource.GetGpuMemoryUsage();
				resource.UnloadFromGpu();
				resource.gpuState = GpuResource::GpuState::Unloaded;
				freedMemory += memoryFreed;
				DEBUG_INFO("Freed '%s' from GPU (%zu bytes)", resource.filePath, memoryFreed);
			}
		}

		DEBUG_INFO("Freed '%zu' bytes from GPU", freedMemory);
	}

	void HandleGpuContextLost()
	{
		DEBUG_INFO("GPU context lost! Marking all GPU resources for reload...");

		for (auto& entry : this->m_resources)
		{
			if (entry.resource.gpuState == GpuResource::GpuState::LoadedToGpu)
			{
				entry.resource.gpuState = GpuResource::GpuState::GpuLost;
			}
		}
	}

	void ReloadAllGpuResources(GameContext& context)
	{
		DEBUG_INFO("Reloading all GPU resources after context restore...");

		for (auto& entry : this->m_resources)
		{
			T& resource = entry.resource;
			if (resource.gpuState == GpuResource::GpuState::GpuLost)
			{
				if (resource.LoadToGpu(context))
				{
					resource.gpuState = GpuResource::GpuState::LoadedToGpu;
					DEBUG_INFO("Reloaded '%s' to GPU", resource.filePath);
				}
			}
		}
	}

	// Added up from what is on the GPU now rather than kept as a running total: UI elements and the sprite renderer
	// call a resource's LoadToGpu() themselves, and a total that missed those uploads ran below zero when they were freed.
	size_t GetGpuMemoryUsage() const
	{
		size_t total = 0;
		for (const auto& entry : this->m_resources)
		{
			if (entry.resource.gpuState == GpuResource::GpuState::LoadedToGpu)
			{
				total += entry.resource.GetGpuMemoryUsage();
			}
		}
		return total;
	}
	size_t GetMaxGpuMemory() const
	{
		return m_maxGpuMemory;
	}
	float GetGpuMemoryUsagePercent() const
	{
		return m_maxGpuMemory > 0 ? (float)GetGpuMemoryUsage() / m_maxGpuMemory * 100.0f : 0.0f;
	}
};
}  // namespace Resource
}  // namespace Struktur

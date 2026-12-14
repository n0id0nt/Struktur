#include "UIRenderer.h"

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Debug/Assertions.h"
#include "Engine/Core/GameData.h"
#include "Engine/GameContext.h"
#include "Engine/Renderer/EmbeddedShaders.h"
#include "Engine/Renderer/GraphicsDevice.h"
#include "Engine/Renderer/QuadVertex.h"
#include "Engine/UI/UIElement.h"

void Struktur::Renderer::UIRenderer::Initialise(GraphicsDevice& device)
{
	RegisterEmbeddedShaders(Shaders::UIShaders());
	// The backdrop's passes come first, so the UI draws over the copy they make of the game's picture.
	m_device = &device;
	m_backdropBlur.Initialise(device);
	// Sequential keeps the UI tree's z-index paint order instead of letting bgfx reorder by state.
	m_viewId = device.AddView(GraphicsDevice::ViewTarget::Overlay, true);

	m_texColorSampler = bgfx::createUniform("s_texColor", bgfx::UniformType::Sampler);
	m_shapeUniform    = bgfx::createUniform("u_uiShape", bgfx::UniformType::Vec4);
	m_effectUniform   = bgfx::createUniform("u_uiEffect", bgfx::UniformType::Vec4);
	m_tintAUniform    = bgfx::createUniform("u_uiTintA", bgfx::UniformType::Vec4);
	m_tintBUniform    = bgfx::createUniform("u_uiTintB", bgfx::UniformType::Vec4);

	uint8_t whitePixel[4] = {255, 255, 255, 255};
	m_whiteTexture = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(whitePixel, 4));
	ASSERT_MSG(bgfx::isValid(m_whiteTexture), "Failed to create UI white texture");
}

void Struktur::Renderer::UIRenderer::Shutdown()
{
	if (m_device)
	{
		m_backdropBlur.Shutdown(*m_device);
		m_device = nullptr;
	}
	bgfx::UniformHandle* const backdropUniforms[] = {&m_effectUniform, &m_tintAUniform, &m_tintBUniform};
	for (bgfx::UniformHandle* uniform : backdropUniforms)
	{
		if (bgfx::isValid(*uniform))
		{
			bgfx::destroy(*uniform);
			*uniform = BGFX_INVALID_HANDLE;
		}
	}
	if (bgfx::isValid(m_whiteTexture))
	{
		bgfx::destroy(m_whiteTexture);
		m_whiteTexture = BGFX_INVALID_HANDLE;
	}
	if (bgfx::isValid(m_texColorSampler))
	{
		bgfx::destroy(m_texColorSampler);
		m_texColorSampler = BGFX_INVALID_HANDLE;
	}
	if (bgfx::isValid(m_shapeUniform))
	{
		bgfx::destroy(m_shapeUniform);
		m_shapeUniform = BGFX_INVALID_HANDLE;
	}
}

void Struktur::Renderer::UIRenderer::SetupView(GameContext& context)
{
	Core::GameData& gameData = context.GetGameData();
	glm::mat4 identity(1.0f);
	// Screen-space, top-left origin, sized to the game's logical resolution (not the real window) - matches
	// SpriteBatchRenderer's camera projection sizing convention so UI lines up with the same target when
	// GraphicsDevice::SetWorldRenderTarget redirects both views into the editor's Game Viewport framebuffer.
	glm::mat4 proj = glm::ortho(0.0f, (float)gameData.gameWidth, (float)gameData.gameHeight, 0.0f, -1.0f, 1.0f);
	bgfx::setViewTransform(m_viewId, glm::value_ptr(identity), glm::value_ptr(proj));
	m_uiWidth  = (float)gameData.gameWidth;
	m_uiHeight = (float)gameData.gameHeight;
}

// Fills one quad's 4 vertices (position/UV/packed color), CCW starting top-left - shared by every batch-write
// function below (DrawRect/DrawRectOutline/DrawTexturedRect/DrawText), so this layout/winding only exists in
// one place. shearX (default 0, every existing caller unaffected) skews the top edge rightward by shearX*h
// relative to the bottom edge, turning the rectangle into a parallelogram - DrawText's synthetic-italic
// fallback (see UIRichLabel::ResolveFont) is the only caller that ever passes a non-zero value. Pure
// CPU-side geometry, no shader/vertex-format change needed.
static void FillQuadVertices(Struktur::Renderer::QuadVertex* quad, float x, float y, float width, float height,
                             float u0, float v0, float u1, float v1, uint32_t abgr, float shearX = 0.0f)
{
	float topShift = shearX * height;
	quad[0] = {x + topShift, y, u0, v0, abgr};
	quad[1]        = {x + width + topShift, y, u1, v0, abgr};
	quad[2]        = {x + width, y + height, u1, v1, abgr};
	quad[3]        = {x, y + height, u0, v1, abgr};
}

// --- Batch storage (see UIRenderer's class comment) ---

Struktur::Renderer::UIBatchHandle Struktur::Renderer::UIRenderer::CreateBatch()
{
	uint32_t index;
	if (!m_freeBatchSlots.empty())
	{
		index = m_freeBatchSlots.back();
		m_freeBatchSlots.pop_back();
	}
	else
	{
		index = (uint32_t)m_batches.size();
		m_batches.emplace_back();
	}

	// Reset to a fresh, fully-zeroed UIBatch regardless of which path above was taken - UIBatch::clipRect has
	// no in-class default initializer, so a plain default-constructed UIBatch would leave it indeterminate.
	UIBatch& batch = m_batches[index];
	batch          = UIBatch{};
	batch.active   = true;

	static const bgfx::VertexLayout spriteLayout = BuildQuadVertexLayout();
	batch.vb = bgfx::createDynamicVertexBuffer(kInitialBatchQuadCapacity * 4, spriteLayout, BGFX_BUFFER_ALLOW_RESIZE);
	batch.ib = bgfx::createDynamicIndexBuffer(kInitialBatchQuadCapacity * 6, BGFX_BUFFER_ALLOW_RESIZE);
	ASSERT_MSG(bgfx::isValid(batch.vb), "Failed to create UI batch vertex buffer");
	ASSERT_MSG(bgfx::isValid(batch.ib), "Failed to create UI batch index buffer");

	return UIBatchHandle{index};
}

void Struktur::Renderer::UIRenderer::DestroyBatch(UIBatchHandle handle)
{
	ASSERT_MSG(handle.IsValid() && handle.index < m_batches.size(), "DestroyBatch: invalid batch handle (index %u)",
	           handle.index);
	if (!handle.IsValid() || handle.index >= m_batches.size())
	{
		return;
	}

	UIBatch& batch = m_batches[handle.index];
	ASSERT_MSG(batch.active, "DestroyBatch: batch %u already destroyed (double-destroy)", handle.index);
	if (!batch.active)
	{
		return;
	}

	if (bgfx::isValid(batch.vb))
	{
		bgfx::destroy(batch.vb);
	}
	if (bgfx::isValid(batch.ib))
	{
		bgfx::destroy(batch.ib);
	}

	batch = UIBatch{};
	m_freeBatchSlots.push_back(handle.index);
}

void Struktur::Renderer::UIRenderer::SetBatchDrawOrder(UIBatchHandle handle, int32_t drawOrder)
{
	ASSERT_MSG(handle.IsValid() && handle.index < m_batches.size(),
	           "SetBatchDrawOrder: invalid batch handle (index %u)", handle.index);
	if (!handle.IsValid() || handle.index >= m_batches.size())
	{
		return;
	}
	m_batches[handle.index].drawOrder = drawOrder;
}

void Struktur::Renderer::UIRenderer::SetBatchRoot(UI::UIElement* element, bool isRoot)
{
	if (!element || element->IsBatchRoot() == isRoot)
	{
		return;
	}
	if (!isRoot && !element->GetParent() && element->m_uiManager)
	{
		DEBUG_WARNING("UIRenderer::SetBatchRoot: a top-level UI element must keep its own batch - ignored");
		return;
	}

	element->SetBatchRoot(isRoot);
	UI::UIElement* root    = element->GetRoot();
	UIBatchHandle rootBatch = root->GetBatch();
	if (!rootBatch.IsValid() && !root->IsBatchRoot())
	{
		// Not assigned yet (still being built, not attached anywhere): the flag is all there is to set - the first
		// AssignBatches pass over this tree (UIManager.addUIElement / addChild) honours it.
		return;
	}
	AssignBatches(root, rootBatch);

	// Its quads have moved into the batch it now shares, so the one it owned is empty - free it (UIElement::Dispose
	// only destroys an owned batch while the element is still a batch root).
	if (!isRoot && element->m_ownBatch.IsValid())
	{
		DestroyBatch(element->m_ownBatch);
		element->m_ownBatch = UIBatchHandle{};
	}
}

void Struktur::Renderer::UIRenderer::SetBatchClip(UIBatchHandle handle, const Util::Math::Rect& clipRect)
{
	ASSERT_MSG(handle.IsValid() && handle.index < m_batches.size(), "SetBatchClip: invalid batch handle (index %u)",
	           handle.index);
	if (!handle.IsValid() || handle.index >= m_batches.size())
	{
		return;
	}
	m_batches[handle.index].clipRect = clipRect;
	m_batches[handle.index].hasClip  = true;
}

void Struktur::Renderer::UIRenderer::ClearBatchClip(UIBatchHandle handle)
{
	ASSERT_MSG(handle.IsValid() && handle.index < m_batches.size(),
	           "ClearBatchClip: invalid batch handle (index %u)", handle.index);
	if (!handle.IsValid() || handle.index >= m_batches.size())
	{
		return;
	}
	m_batches[handle.index].hasClip = false;
}

Struktur::Renderer::UIBatchSlot Struktur::Renderer::UIRenderer::AllocateOrResizeSlot(UIBatchHandle batchHandle,
                                                                                     UIBatchSlot existing,
                                                                                     uint32_t quadCount)
{
	ASSERT_MSG(batchHandle.IsValid() && batchHandle.index < m_batches.size(),
	           "AllocateOrResizeSlot: invalid batch handle (index %u)", batchHandle.index);
	if (!batchHandle.IsValid() || batchHandle.index >= m_batches.size())
	{
		return existing;
	}
	UIBatch& batch = m_batches[batchHandle.index];

	if (existing.quadCapacity >= quadCount)
	{
		existing.quadCount = quadCount;
		batch.dirty        = true;
		return existing;
	}

	// Moving. Release the old region first - its last-written quads must stop drawing (or a label's previous text
	// would ghost behind its new one), and freeing it before searching lets it merge with free neighbours, so a
	// slot at the end of the batch effectively grows in place. existing.quadCapacity == 0 is a first-ever
	// allocation (default-constructed UIBatchSlot): nothing to release, and no headroom, because most elements
	// (panels, nine-slices, images) never change their quad count. Only a slot that has already outgrown its
	// capacity once gets ceil(quadCount * 1.5).
	bool regrowth = existing.quadCapacity > 0;
	if (regrowth)
	{
		ReleaseSlot(batchHandle, existing);
	}
	uint32_t newQuadCapacity = regrowth ? (quadCount * 3 + 1) / 2 : quadCount;

	UIBatchSlot slot;
	slot.quadCapacity = newQuadCapacity;
	slot.quadCount    = quadCount;
	// A zero-capacity slot points nowhere; offset 0 keeps ValidateSlotCapacity's bounds check true even after the
	// batch is trimmed below whatever its end used to be.
	slot.vertexOffset = newQuadCapacity > 0 ? AllocateQuadRange(batch, newQuadCapacity) * 4 : 0;
	batch.dirty       = true;
	return slot;
}

void Struktur::Renderer::UIRenderer::ReleaseSlot(UIBatchHandle batchHandle, const UIBatchSlot& slot)
{
	if (!batchHandle.IsValid() || batchHandle.index >= m_batches.size() || slot.quadCapacity == 0)
	{
		return;
	}
	UIBatch& batch = m_batches[batchHandle.index];
	if (!batch.active || (uint64_t)slot.vertexOffset + (uint64_t)slot.quadCapacity * 4 > batch.cpuVertices.size())
	{
		return;
	}

	ClearSlotFrom(batchHandle, slot, 0);
	FreeQuadRange(batch, slot.vertexOffset / 4, slot.quadCapacity);
}

uint32_t Struktur::Renderer::UIRenderer::AllocateQuadRange(UIBatch& batch, uint32_t quadCount)
{
	for (size_t i = 0; i < batch.freeRegions.size(); ++i)
	{
		UIFreeRegion& region = batch.freeRegions[i];
		if (region.quadCount < quadCount)
		{
			continue;
		}
		uint32_t firstQuad = region.firstQuad;
		region.firstQuad += quadCount;
		region.quadCount -= quadCount;
		if (region.quadCount == 0)
		{
			batch.freeRegions.erase(batch.freeRegions.begin() + (ptrdiff_t)i);
		}
		return firstQuad;
	}

	uint32_t firstQuad = (uint32_t)(batch.cpuVertices.size() / 4);
	ResizeQuadArrays(batch, firstQuad + quadCount);
	return firstQuad;
}

// std::lower_bound predicate: the free list is kept sorted by firstQuad.
static bool RegionStartsBefore(const Struktur::Renderer::UIFreeRegion& region, uint32_t quad)
{
	return region.firstQuad < quad;
}

void Struktur::Renderer::UIRenderer::FreeQuadRange(UIBatch& batch, uint32_t firstQuad, uint32_t quadCount)
{
	std::vector<UIFreeRegion>& regions = batch.freeRegions;
	auto next = std::lower_bound(regions.begin(), regions.end(), firstQuad, RegionStartsBefore);

	// A range overlapping one that's already free means some slot was released twice (or two slots overlapped) -
	// merging it would corrupt the list, so refuse.
	bool overlapsNext = next != regions.end() && firstQuad + quadCount > next->firstQuad;
	bool overlapsPrev = next != regions.begin() && (next - 1)->firstQuad + (next - 1)->quadCount > firstQuad;
	ASSERT_MSG(!overlapsNext && !overlapsPrev, "ReleaseSlot: quads %u..%u are already free (double release?)",
	           firstQuad, firstQuad + quadCount - 1);
	if (overlapsNext || overlapsPrev)
	{
		return;
	}

	auto region = regions.insert(next, UIFreeRegion{firstQuad, quadCount});
	if (region + 1 != regions.end() && region->firstQuad + region->quadCount == (region + 1)->firstQuad)
	{
		region->quadCount += (region + 1)->quadCount;
		regions.erase(region + 1);
	}
	if (region != regions.begin() && (region - 1)->firstQuad + (region - 1)->quadCount == region->firstQuad)
	{
		(region - 1)->quadCount += region->quadCount;
		region = regions.erase(region) - 1;
	}

	// Free space at the very end isn't worth keeping (or uploading) - shrink the batch instead.
	uint32_t quadTotal = (uint32_t)(batch.cpuVertices.size() / 4);
	if (region->firstQuad + region->quadCount == quadTotal)
	{
		uint32_t newTotal = region->firstQuad;
		regions.erase(region);
		ResizeQuadArrays(batch, newTotal);
	}
	batch.dirty = true;
}

void Struktur::Renderer::UIRenderer::ResizeQuadArrays(UIBatch& batch, uint32_t quadTotal)
{
	// New quads start not-live (nothing indexes them until a DrawX writes there) on the white texture.
	batch.cpuVertices.resize((size_t)quadTotal * 4, QuadVertex{0.0f, 0.0f, 0.0f, 0.0f, 0});
	batch.quadTextures.resize(quadTotal, m_whiteTexture);
	batch.quadKinds.resize(quadTotal, UIQuadKind::TEXTURE);
	batch.quadShapes.resize(quadTotal, glm::vec4(0.0f));
	batch.quadEffects.resize(quadTotal, glm::vec4(0.0f));
	batch.quadZIndex.resize(quadTotal, 0);
	batch.quadLive.resize(quadTotal, 0);
}

// One entry in Flush's merged draw order: a batch or an animated batch (see the comment in Flush).
struct FlushItem
{
	bool isAnimated;
	uint32_t index;
	int32_t drawOrder;
};

static bool LowerDrawOrderFirst(const FlushItem& lhs, const FlushItem& rhs)
{
	return lhs.drawOrder < rhs.drawOrder;
}

void Struktur::Renderer::UIRenderer::Flush(GameContext& context)
{
	uint64_t drawState = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
	                     BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA);

	// Active batches AND active animated batches, merged into one drawOrder-sorted sequence - separate handle
	// spaces (see AnimatedBatchHandle) but they still need to interleave correctly by z-order with each other
	// (a wave-text UIRichLabel behind/in front of a sibling panel, say), not just within their own kind.
	// isAnimated + index distinguishes which vector/submit path each entry needs.
	std::vector<FlushItem> order;
	order.reserve(m_batches.size() + m_animBatches.size());
	for (uint32_t i = 0; i < (uint32_t)m_batches.size(); ++i)
	{
		if (m_batches[i].active)
		{
			order.push_back({false, i, m_batches[i].drawOrder});
		}
	}
	for (uint32_t i = 0; i < (uint32_t)m_animBatches.size(); ++i)
	{
		if (m_animBatches[i].active)
		{
			order.push_back({true, i, m_animBatches[i].drawOrder});
		}
	}
	std::sort(order.begin(), order.end(), LowerDrawOrderFirst);

	if (m_device)
	{
		m_backdropReferenceHeight = static_cast<float>(context.GetGameData().gameHeight);
		m_backdropTexture =
		    m_backdropBlur.Update(*m_device, m_backdropRequested, m_backdropSigma, m_backdropReferenceHeight);
		m_backdropRequested = false;
		m_backdropSharpTexture = BGFX_INVALID_HANDLE;
		if (bgfx::isValid(m_backdropTexture))
		{
			m_backdropSharpTexture = m_backdropBlur.GetSceneTexture();
		}
	}

	for (const FlushItem& item : order)
	{
		if (item.isAnimated)
		{
			SubmitAnimatedBatch(context, m_animBatches[item.index], drawState);
		}
		else
		{
			SubmitBatch(m_batches[item.index], drawState);
		}
	}
}

void Struktur::Renderer::UIRenderer::SubmitBatch(UIBatch& batch, uint64_t drawState)
{
	uint32_t quadCount = (uint32_t)(batch.cpuVertices.size() / 4);

	if (batch.dirty)
	{
		// Draw order within this one batch (see UIBatch::sortedQuadOrder) - only quads something is actually
		// drawing (see UIBatch::quadLive); slot headroom, cleared text tails, hidden/disposed elements and free
		// regions never reach the index buffer. Sorted z-index first, then the quad's own raw index as a stable
		// "order added to the batch" tiebreak for equal z-indices, since std::sort isn't guaranteed stable and quad
		// index already reflects original write/allocation order.
		ASSERT_MSG(quadCount <= kMaxBatchQuads,
		           "UI batch holds %u quads, more than 16-bit indices can address (%u) - the excess won't draw",
		           quadCount, kMaxBatchQuads);
		uint32_t addressableQuads = std::min(quadCount, kMaxBatchQuads);
		batch.sortedQuadOrder.clear();
		for (uint32_t quad = 0; quad < addressableQuads; ++quad)
		{
			if (batch.quadLive[quad])
			{
				batch.sortedQuadOrder.push_back(quad);
			}
		}
		std::sort(batch.sortedQuadOrder.begin(), batch.sortedQuadOrder.end(),
		          [&batch](uint32_t lhsQuad, uint32_t rhsQuad)
		          {
			          if (batch.quadZIndex[lhsQuad] != batch.quadZIndex[rhsQuad])
			          {
				          return batch.quadZIndex[lhsQuad] < batch.quadZIndex[rhsQuad];
			          }
			          return lhsQuad < rhsQuad;
		          });

		// Index content is otherwise a fixed, deterministic pattern (the same 0,1,2,0,2,3-per-quad layout
		// SpriteBatchRenderer's own transient sprite batches use) - not worth mirroring on UIBatch itself alongside
		// cpuVertices, so it's rebuilt here whenever an upload is actually needed. Built by walking
		// sortedQuadOrder - a quad's vertex data never moves from wherever AllocateOrResizeSlot placed it, only
		// which index-buffer position references it, so base is still that quad's own real vertexOffset-derived
		// index, just written at its sorted slot. Sized to the live quads, not the batch's allocated capacity.
		//
		// Also derives runs (see UIBatch::runs/UIBatchRun) in this same pass, rather than re-walking
		// sortedQuadOrder a second time just to redetect texture-run boundaries every single frame in the
		// submit loop below (mirroring ImGui's ImDrawList: a cached draw list, rebuilt only when something
		// actually changed) - this is the only place either the index buffer or runs are allowed to change,
		// so both staying in sync only costs anything on the same frames re-upload was already unavoidable.
		uint32_t liveQuads = (uint32_t)batch.sortedQuadOrder.size();
		batch.runs.clear();
		if (liveQuads > 0)
		{
			std::vector<uint16_t> indices((size_t)liveQuads * 6);
			bgfx::TextureHandle runTexture = batch.quadTextures[batch.sortedQuadOrder[0]];
			UIQuadKind runKind             = batch.quadKinds[batch.sortedQuadOrder[0]];
			glm::vec4 runShape             = batch.quadShapes[batch.sortedQuadOrder[0]];
			glm::vec4 runEffect            = batch.quadEffects[batch.sortedQuadOrder[0]];
			for (uint32_t i = 0; i < liveQuads; ++i)
			{
				uint16_t base      = (uint16_t)(batch.sortedQuadOrder[i] * 4);
				indices[i * 6 + 0] = base + 0;
				indices[i * 6 + 1] = base + 1;
				indices[i * 6 + 2] = base + 2;
				indices[i * 6 + 3] = base + 0;
				indices[i * 6 + 4] = base + 2;
				indices[i * 6 + 5] = base + 3;

				bgfx::TextureHandle quadTexture = batch.quadTextures[batch.sortedQuadOrder[i]];
				const UIQuadKind quadKind       = batch.quadKinds[batch.sortedQuadOrder[i]];
				const glm::vec4 quadShape       = batch.quadShapes[batch.sortedQuadOrder[i]];
				const glm::vec4 quadEffect      = batch.quadEffects[batch.sortedQuadOrder[i]];
				const bool shaped               = quadKind == UIQuadKind::SOFT_RECT || quadKind == UIQuadKind::BACKDROP ||
				                    quadKind == UIQuadKind::BACKDROP_SHARP;
				if (quadTexture.idx != runTexture.idx || quadKind != runKind ||
				    (shaped && (quadShape != runShape || quadEffect != runEffect)))
				{
					batch.runs.push_back(UIBatchRun{i, runTexture, runKind, runShape, runEffect});
					runTexture = quadTexture;
					runKind    = quadKind;
					runShape   = quadShape;
					runEffect  = quadEffect;
				}
			}
			batch.runs.push_back(UIBatchRun{liveQuads, runTexture, runKind, runShape, runEffect});

			bgfx::update(batch.vb, 0,
			             bgfx::copy(batch.cpuVertices.data(), (uint32_t)(batch.cpuVertices.size() * sizeof(QuadVertex))));
			bgfx::update(batch.ib, 0, bgfx::copy(indices.data(), (uint32_t)(indices.size() * sizeof(uint16_t))));
		}
		batch.dirty = false;
	}

	// Nothing live (an empty or fully hidden batch) - no draw calls at all rather than draws of nothing.
	if (batch.runs.empty())
	{
		return;
	}

	// Just walks the cached runs (see above) - no per-frame texture-boundary detection. Every run draws from
	// this one persistent vb/ib via offset+count rather than a fresh transient buffer, since the vertex data
	// itself was already uploaded above (if dirty). This is what lets e.g. a panel's white-texture
	// background/border and a label's font-atlas text safely share one batch, each still drawing at its own
	// z-index rather than in raw write order.
	uint32_t runStart = 0;
	for (const UIBatchRun& run : batch.runs)
	{
		// Nothing to show yet (see UIBackdropBlur::Update).
		const bool isBackdrop = run.kind == UIQuadKind::BACKDROP || run.kind == UIQuadKind::BACKDROP_SHARP;
		if (isBackdrop && !bgfx::isValid(m_backdropTexture))
		{
			runStart = run.endQuad;
			continue;
		}

		// The index buffer's values are absolute vertex indices (base = quad*4 across the whole batch, see
		// the rebuild above), not relative to this run. bgfx applies setVertexBuffer's startVertex by
		// rebasing which vertex each index resolves to (offsetting the buffer binding itself), so passing
		// runStart*4 here on top of already-absolute indices would double-offset every run after the
		// first - reading some other quad's vertex data (wrong position/UV) while still drawing it with
		// this run's texture. Always bind from vertex 0 and let the index values (via setIndexBuffer's
		// offset below) do the addressing.
		bgfx::setVertexBuffer(0, batch.vb, 0, quadCount * 4);
		bgfx::setIndexBuffer(batch.ib, runStart * 6, (run.endQuad - runStart) * 6);
		// A backdrop samples the game's picture instead of its quad's texture. (One setTexture per draw call.)
		if (isBackdrop)
		{
			const bgfx::TextureHandle picture =
			    run.kind == UIQuadKind::BACKDROP_SHARP ? m_backdropSharpTexture : m_backdropTexture;
			bgfx::setTexture(0, m_texColorSampler, picture, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
		}
		else
		{
			bgfx::setTexture(0, m_texColorSampler, run.texture);
		}
		if (batch.hasClip)
		{
			// The clip is in the UI's own units; the scissor is in pixels of the picture, which may be bigger.
			const float scaleX = (float)m_device->GetGameViewWidth() / m_uiWidth;
			const float scaleY = (float)m_device->GetGameViewHeight() / m_uiHeight;
			bgfx::setScissor((uint16_t)(batch.clipRect.x * scaleX), (uint16_t)(batch.clipRect.y * scaleY),
			                 (uint16_t)(batch.clipRect.width * scaleX), (uint16_t)(batch.clipRect.height * scaleY));
		}
		bgfx::setState(drawState);
		const char* program = "sprite";
		if (run.kind == UIQuadKind::COVERAGE)
		{
			program = "spriteCoverage";
		}
		else if (run.kind == UIQuadKind::SOFT_RECT)
		{
			bgfx::setUniform(m_shapeUniform, glm::value_ptr(run.shape));
			program = "uiShadow";
		}
		else if (isBackdrop)
		{
			bgfx::setUniform(m_shapeUniform, glm::value_ptr(run.shape));
			bgfx::setUniform(m_effectUniform, glm::value_ptr(run.effect));
			bgfx::setUniform(m_tintAUniform, glm::value_ptr(m_backdropTintA));
			bgfx::setUniform(m_tintBUniform, glm::value_ptr(m_backdropTintB));
			program = "uiBackdrop";
		}
		bgfx::submit(m_viewId, GetEmbeddedProgram(program));

		runStart = run.endQuad;
	}
}

void Struktur::Renderer::UIRenderer::SubmitAnimatedBatch(GameContext& context, AnimatedTextBatch& batch,
                                                          uint64_t drawState)
{
	uint32_t quadCount = (uint32_t)(batch.cpuVertices.size() / 4);
	if (quadCount == 0)
	{
		return;
	}

	if (batch.dirty)
	{
		// No sortedQuadOrder/run-splitting needed here (unlike SubmitBatch) - one AnimatedTextBatch always
		// holds exactly one texture/effect-param group by construction (see AnimatedTextBatch's own comment),
		// so the index pattern is just the plain 0,1,2,0,2,3-per-quad layout in original write order.
		std::vector<uint16_t> indices(quadCount * 6);
		for (uint32_t i = 0; i < quadCount; ++i)
		{
			uint16_t base       = (uint16_t)(i * 4);
			indices[i * 6 + 0] = base + 0;
			indices[i * 6 + 1] = base + 1;
			indices[i * 6 + 2] = base + 2;
			indices[i * 6 + 3] = base + 0;
			indices[i * 6 + 4] = base + 2;
			indices[i * 6 + 5] = base + 3;
		}
		bgfx::update(batch.vb, 0,
		             bgfx::copy(batch.cpuVertices.data(),
		                        (uint32_t)(batch.cpuVertices.size() * sizeof(AnimQuadVertex))));
		bgfx::update(batch.ib, 0, bgfx::copy(indices.data(), (uint32_t)(indices.size() * sizeof(uint16_t))));
		batch.dirty = false;
	}

	// Time + every effect type's params, rebound every single submit regardless of dirty - this (not the
	// vertex data, which is only rebuilt above when the label's content actually changes) is what makes the
	// already-uploaded quads actually move/pulse frame to frame. An inactive effect's uniforms are simply
	// never read by the shader for a vertex whose packed animEffectMask doesn't set that bit, so binding all
	// of them unconditionally here (rather than branching per-batch on which bits are active) is harmless.
	double timeSource  = batch.useUnscaledTime ? context.GetTimeSystem().unscaledTime : context.GetTimeSystem().scaledTime;
	float timeValue[4] = {(float)timeSource, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("time"), timeValue);
	float waveAmplitude[4] = {batch.waveAmplitude, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("waveAmplitude"), waveAmplitude);
	float waveFrequency[4] = {batch.waveFrequency, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("waveFrequency"), waveFrequency);
	float shakeRate[4] = {batch.shakeRate, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("shakeRate"), shakeRate);
	float shakeLevel[4] = {batch.shakeLevel, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("shakeLevel"), shakeLevel);
	float pulseFrequency[4] = {batch.pulseFrequency, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("pulseFrequency"), pulseFrequency);
	float rainbowFrequency[4] = {batch.rainbowFrequency, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("rainbowFrequency"), rainbowFrequency);
	float rainbowSaturation[4] = {batch.rainbowSaturation, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("rainbowSaturation"), rainbowSaturation);
	float rainbowValue[4] = {batch.rainbowValue, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("rainbowValue"), rainbowValue);
	float tornadoRadius[4] = {batch.tornadoRadius, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("tornadoRadius"), tornadoRadius);
	float tornadoFrequency[4] = {batch.tornadoFrequency, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("tornadoFrequency"), tornadoFrequency);
	float fadeStart[4] = {batch.fadeStart, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("fadeStart"), fadeStart);
	float fadeLength[4] = {batch.fadeLength, 0.0f, 0.0f, 0.0f};
	bgfx::setUniform(GetOrCreateUniform("fadeLength"), fadeLength);

	bgfx::setVertexBuffer(0, batch.vb, 0, quadCount * 4);
	bgfx::setIndexBuffer(batch.ib, 0, quadCount * 6);
	bgfx::setTexture(0, m_texColorSampler, batch.texture);
	bgfx::setState(drawState);
	bgfx::submit(m_viewId, GetEmbeddedProgram("richTextAnim"));
}

Struktur::Renderer::AnimatedBatchHandle Struktur::Renderer::UIRenderer::CreateOrUpdateAnimatedBatch(
    AnimatedBatchHandle existing, const std::vector<AnimQuadVertex>& vertices, bgfx::TextureHandle texture,
    const AnimationUniformValues& params, int32_t drawOrder)
{
	AnimatedBatchHandle handle = existing;
	if (!handle.IsValid())
	{
		uint32_t index;
		if (!m_freeAnimBatchSlots.empty())
		{
			index = m_freeAnimBatchSlots.back();
			m_freeAnimBatchSlots.pop_back();
		}
		else
		{
			index = (uint32_t)m_animBatches.size();
			m_animBatches.emplace_back();
		}

		AnimatedTextBatch& fresh = m_animBatches[index];
		fresh                    = AnimatedTextBatch{};
		fresh.active             = true;

		static const bgfx::VertexLayout animLayout = BuildAnimQuadVertexLayout();
		fresh.vb =
		    bgfx::createDynamicVertexBuffer(kInitialBatchQuadCapacity * 4, animLayout, BGFX_BUFFER_ALLOW_RESIZE);
		fresh.ib = bgfx::createDynamicIndexBuffer(kInitialBatchQuadCapacity * 6, BGFX_BUFFER_ALLOW_RESIZE);
		ASSERT_MSG(bgfx::isValid(fresh.vb), "Failed to create animated text batch vertex buffer");
		ASSERT_MSG(bgfx::isValid(fresh.ib), "Failed to create animated text batch index buffer");

		handle = AnimatedBatchHandle{index};
	}

	AnimatedTextBatch& batch = m_animBatches[handle.index];
	batch.cpuVertices        = vertices;
	batch.texture            = texture;
	batch.waveAmplitude      = params.waveAmplitude;
	batch.waveFrequency      = params.waveFrequency;
	batch.shakeRate          = params.shakeRate;
	batch.shakeLevel         = params.shakeLevel;
	batch.pulseFrequency     = params.pulseFrequency;
	batch.rainbowFrequency   = params.rainbowFrequency;
	batch.rainbowSaturation  = params.rainbowSaturation;
	batch.rainbowValue       = params.rainbowValue;
	batch.tornadoRadius      = params.tornadoRadius;
	batch.tornadoFrequency   = params.tornadoFrequency;
	batch.fadeStart          = params.fadeStart;
	batch.fadeLength         = params.fadeLength;
	batch.useUnscaledTime    = params.useUnscaledTime;
	batch.drawOrder          = drawOrder;
	batch.dirty              = true;
	return handle;
}

void Struktur::Renderer::UIRenderer::DestroyAnimatedBatch(AnimatedBatchHandle handle)
{
	if (!handle.IsValid() || handle.index >= m_animBatches.size())
	{
		return;
	}
	AnimatedTextBatch& batch = m_animBatches[handle.index];
	if (!batch.active)
	{
		return;
	}

	if (bgfx::isValid(batch.vb))
	{
		bgfx::destroy(batch.vb);
	}
	if (bgfx::isValid(batch.ib))
	{
		bgfx::destroy(batch.ib);
	}

	batch = AnimatedTextBatch{};
	m_freeAnimBatchSlots.push_back(handle.index);
}

// --- Batch writes (see UIRenderer's class comment) ---

Struktur::Renderer::UIBatch* Struktur::Renderer::UIRenderer::ResolveBatch(UIBatchHandle handle, const char* callerName)
{
	ASSERT_MSG(handle.IsValid() && handle.index < m_batches.size(), "%s: invalid batch handle (index %u)", callerName,
	           handle.index);
	if (!handle.IsValid() || handle.index >= m_batches.size())
	{
		return nullptr;
	}
	return &m_batches[handle.index];
}

bool Struktur::Renderer::UIRenderer::ValidateSlotCapacity(const UIBatch& batch, const UIBatchSlot& slot,
                                                          uint32_t quadsNeeded, const char* callerName)
{
	bool fits = slot.quadCapacity >= quadsNeeded &&
	            (uint64_t)slot.vertexOffset + (uint64_t)slot.quadCapacity * 4 <= batch.cpuVertices.size();
	ASSERT_MSG(fits, "%s: slot (offset %u, capacity %u) can't hold %u quads (batch has %u vertices)", callerName,
	           slot.vertexOffset, slot.quadCapacity, quadsNeeded, (uint32_t)batch.cpuVertices.size());
	return fits;
}

void Struktur::Renderer::UIRenderer::DrawRect(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                               const Util::Math::Rect& rect, const Util::Color& color, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawRect");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 1, "DrawRect"))
	{
		return;
	}

	batch->quadTextures[slot.vertexOffset / 4]   = m_whiteTexture;
	batch->quadKinds[slot.vertexOffset / 4]      = UIQuadKind::TEXTURE;
	batch->quadZIndex[slot.vertexOffset / 4]     = zIndex;
	batch->quadLive[slot.vertexOffset / 4]       = 1;
	FillQuadVertices(&batch->cpuVertices[slot.vertexOffset], rect.x, rect.y, rect.width, rect.height, 0.0f, 0.0f, 1.0f,
	                 1.0f, PackColor(color));
	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::DrawSoftRect(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                  const Util::Math::Rect& box, float cornerRadius, float sigma,
                                                  const Util::Color& color, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawSoftRect");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 1, "DrawSoftRect"))
	{
		return;
	}

	const uint32_t quadIndex       = slot.vertexOffset / 4;
	const float halfWidth          = box.width * 0.5f;
	const float halfHeight         = box.height * 0.5f;
	const float reach              = sigma * 3.0f;
	batch->quadTextures[quadIndex] = m_whiteTexture;
	batch->quadKinds[quadIndex]    = UIQuadKind::SOFT_RECT;
	batch->quadShapes[quadIndex]   = glm::vec4(halfWidth, halfHeight, cornerRadius, sigma);
	batch->quadZIndex[quadIndex]   = zIndex;
	batch->quadLive[quadIndex]     = 1;
	// The texture coordinates carry each corner's offset from the box's centre.
	FillQuadVertices(&batch->cpuVertices[quadIndex * 4], box.x - reach, box.y - reach, box.width + reach * 2.0f,
	                 box.height + reach * 2.0f, -halfWidth - reach, -halfHeight - reach, halfWidth + reach,
	                 halfHeight + reach, PackColor(color));
	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::DrawBackdropRect(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                      const Util::Math::Rect& box, float cornerRadius, float opacity,
                                                      const BackdropLens& lens, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawBackdropRect");
	if (!batch || !m_device || !ValidateSlotCapacity(*batch, slot, 1, "DrawBackdropRect"))
	{
		return;
	}

	uint16_t targetWidth  = 0;
	uint16_t targetHeight = 0;
	m_device->GetFinalTarget(targetWidth, targetHeight);
	const float pixelsPerUnit = targetHeight / std::max(m_backdropReferenceHeight, 1.0f);

	const uint32_t quadIndex       = slot.vertexOffset / 4;
	const float halfWidth          = box.width * 0.5f;
	const float halfHeight         = box.height * 0.5f;
	batch->quadTextures[quadIndex] = m_whiteTexture;
	batch->quadKinds[quadIndex]    = lens.sharp ? UIQuadKind::BACKDROP_SHARP : UIQuadKind::BACKDROP;
	batch->quadShapes[quadIndex]   = glm::vec4(halfWidth, halfHeight, cornerRadius, opacity);
	batch->quadEffects[quadIndex] =
	    glm::vec4(lens.fringe * pixelsPerUnit, lens.bend, lens.calmRadius, lens.sharp ? 1.0f : 0.0f);
	batch->quadZIndex[quadIndex]   = zIndex;
	batch->quadLive[quadIndex]     = 1;
	// The texture coordinates carry each corner's offset from the box's centre.
	FillQuadVertices(&batch->cpuVertices[quadIndex * 4], box.x, box.y, box.width, box.height, -halfWidth, -halfHeight,
	                 halfWidth, halfHeight, 0xffffffffu);
	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::SetBackdropLook(float sigma, const Util::Color& innerTint,
                                                     const Util::Color& outerTint)
{
	m_backdropSigma = std::max(sigma, 0.0f);
	m_backdropTintA = glm::vec4(innerTint) / 255.0f;
	m_backdropTintB = glm::vec4(outerTint) / 255.0f;
}

void Struktur::Renderer::UIRenderer::DrawGradientRect(UIBatchHandle batchHandle, const UIBatchSlot& slot, uint32_t quad,
                                                       const Util::Math::Rect& rect, const Util::Color& startColor,
                                                       const Util::Color& endColor, bool vertical, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawGradientRect");
	if (!batch || !ValidateSlotCapacity(*batch, slot, quad + 1, "DrawGradientRect"))
	{
		return;
	}

	const uint32_t quadIndex         = slot.vertexOffset / 4 + quad;
	batch->quadTextures[quadIndex]   = m_whiteTexture;
	batch->quadKinds[quadIndex]      = UIQuadKind::TEXTURE;
	batch->quadZIndex[quadIndex]     = zIndex;
	batch->quadLive[quadIndex]       = 1;
	QuadVertex* vertices             = &batch->cpuVertices[quadIndex * 4];
	const uint32_t start             = PackColor(startColor);
	const uint32_t end               = PackColor(endColor);
	FillQuadVertices(vertices, rect.x, rect.y, rect.width, rect.height, 0.0f, 0.0f, 1.0f, 1.0f, start);
	// FillQuadVertices' corner order: top left, top right, bottom right, bottom left.
	vertices[1].abgr = vertical ? start : end;
	vertices[2].abgr = end;
	vertices[3].abgr = vertical ? end : start;
	batch->dirty     = true;
}

void Struktur::Renderer::UIRenderer::DrawRectOutline(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                      const Util::Math::Rect& rect, float thickness,
                                                      const Util::Color& color, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawRectOutline");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 4, "DrawRectOutline"))
	{
		return;
	}

	uint32_t quadIndex = slot.vertexOffset / 4;
	for (uint32_t i = 0; i < 4; ++i)
	{
		batch->quadTextures[quadIndex + i]   = m_whiteTexture;
		batch->quadKinds[quadIndex + i]      = UIQuadKind::TEXTURE;
		batch->quadZIndex[quadIndex + i]     = zIndex;
		batch->quadLive[quadIndex + i]       = 1;
	}
	uint32_t abgr        = PackColor(color);
	QuadVertex* quadBase = &batch->cpuVertices[slot.vertexOffset];

	// Same top/bottom/left/right 4-bar decomposition as DrawRectOutline, just written into the batch instead of
	// submitted immediately.
	FillQuadVertices(quadBase + 0 * 4, rect.x, rect.y, rect.width, thickness, 0.0f, 0.0f, 1.0f, 1.0f, abgr);
	FillQuadVertices(quadBase + 1 * 4, rect.x, rect.y + rect.height - thickness, rect.width, thickness, 0.0f, 0.0f,
	                 1.0f, 1.0f, abgr);
	FillQuadVertices(quadBase + 2 * 4, rect.x, rect.y, thickness, rect.height, 0.0f, 0.0f, 1.0f, 1.0f, abgr);
	FillQuadVertices(quadBase + 3 * 4, rect.x + rect.width - thickness, rect.y, thickness, rect.height, 0.0f, 0.0f,
	                 1.0f, 1.0f, abgr);

	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::DrawTexturedRect(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                       const Util::Math::Rect& rect, const TextureHandle& texture,
                                                       const Util::Color& tint, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawTexturedRect");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 1, "DrawTexturedRect"))
	{
		return;
	}

	batch->quadTextures[slot.vertexOffset / 4]   = bgfx::TextureHandle{(uint16_t)texture.id};
	batch->quadKinds[slot.vertexOffset / 4]      = UIQuadKind::TEXTURE;
	batch->quadZIndex[slot.vertexOffset / 4]     = zIndex;
	batch->quadLive[slot.vertexOffset / 4]       = 1;
	FillQuadVertices(&batch->cpuVertices[slot.vertexOffset], rect.x, rect.y, rect.width, rect.height, 0.0f, 0.0f, 1.0f,
	                 1.0f, PackColor(tint));
	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::DrawTexturedRectRegion(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                             const Util::Math::Rect& rect,
                                                             const TextureHandle& texture,
                                                             const Util::Math::Rect& sourceRectPixels,
                                                             const Util::Color& tint, int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawTexturedRectRegion");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 1, "DrawTexturedRectRegion"))
	{
		return;
	}

	float texWidth  = (float)texture.width;
	float texHeight = (float)texture.height;
	float u0        = texWidth > 0.0f ? sourceRectPixels.x / texWidth : 0.0f;
	float v0        = texHeight > 0.0f ? sourceRectPixels.y / texHeight : 0.0f;
	float u1        = texWidth > 0.0f ? (sourceRectPixels.x + sourceRectPixels.width) / texWidth : 1.0f;
	float v1        = texHeight > 0.0f ? (sourceRectPixels.y + sourceRectPixels.height) / texHeight : 1.0f;

	batch->quadTextures[slot.vertexOffset / 4]   = bgfx::TextureHandle{(uint16_t)texture.id};
	batch->quadKinds[slot.vertexOffset / 4]      = UIQuadKind::TEXTURE;
	batch->quadZIndex[slot.vertexOffset / 4]     = zIndex;
	batch->quadLive[slot.vertexOffset / 4]       = 1;
	FillQuadVertices(&batch->cpuVertices[slot.vertexOffset], rect.x, rect.y, rect.width, rect.height, u0, v0, u1, v1,
	                 PackColor(tint));
	batch->dirty = true;
}

void Struktur::Renderer::UIRenderer::DrawNineSlice(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                    const Util::Math::Rect& rect, const TextureHandle& texture,
                                                    const NineSliceBorder& border, const Util::Color& tint,
                                                    int32_t zIndex)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawNineSlice");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 9, "DrawNineSlice"))
	{
		return;
	}

	float texWidth  = (float)texture.width;
	float texHeight = (float)texture.height;

	// On-screen corner/edge thickness, clamped so opposing edges never overlap when rect is smaller than the
	// border insets - the source-space boundaries below deliberately keep using the un-clamped border values, so
	// the sampled corner/edge art itself is never distorted by this, only its on-screen size shrinks.
	float left   = std::min(border.left * border.scale, rect.width * 0.5f);
	float right  = std::min(border.right * border.scale, rect.width * 0.5f);
	float top    = std::min(border.top * border.scale, rect.height * 0.5f);
	float bottom = std::min(border.bottom * border.scale, rect.height * 0.5f);

	// Column/row boundaries for the 3x3 grid, source (pixel) and destination (screen) space respectively -
	// index 0/3 are the rect's own edges, 1/2 are the inner border seams.
	float srcColX[4] = {0.0f, border.left, texWidth - border.right, texWidth};
	float srcRowY[4] = {0.0f, border.top, texHeight - border.bottom, texHeight};
	float dstColX[4] = {rect.x, rect.x + left, rect.x + rect.width - right, rect.x + rect.width};
	float dstRowY[4] = {rect.y, rect.y + top, rect.y + rect.height - bottom, rect.y + rect.height};

	uint32_t abgr                   = PackColor(tint);
	uint32_t quadIndex              = slot.vertexOffset / 4;
	QuadVertex* quadBase            = &batch->cpuVertices[slot.vertexOffset];
	bgfx::TextureHandle bgfxTexture = bgfx::TextureHandle{(uint16_t)texture.id};

	int quad = 0;
	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
		{
			float srcX = srcColX[col];
			float srcY = srcRowY[row];
			float srcW = srcColX[col + 1] - srcX;
			float srcH = srcRowY[row + 1] - srcY;

			float dstX = dstColX[col];
			float dstY = dstRowY[row];
			float dstW = dstColX[col + 1] - dstX;
			float dstH = dstRowY[row + 1] - dstY;

			float u0 = texWidth > 0.0f ? srcX / texWidth : 0.0f;
			float v0 = texHeight > 0.0f ? srcY / texHeight : 0.0f;
			float u1 = texWidth > 0.0f ? (srcX + srcW) / texWidth : 1.0f;
			float v1 = texHeight > 0.0f ? (srcY + srcH) / texHeight : 1.0f;

			batch->quadTextures[quadIndex + quad]   = bgfxTexture;
			batch->quadKinds[quadIndex + quad]      = UIQuadKind::TEXTURE;
			batch->quadZIndex[quadIndex + quad]     = zIndex;
			batch->quadLive[quadIndex + quad]       = 1;
			FillQuadVertices(quadBase + quad * 4, dstX, dstY, dstW, dstH, u0, v0, u1, v1, abgr);
			++quad;
		}
	}

	batch->dirty = true;
}

uint32_t Struktur::Renderer::UIRenderer::DrawText(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                   const Text::Font& font, const std::string& text,
                                                   const glm::vec2& position, float fontSize, const Util::Color& color,
                                                   int32_t zIndex, float shearAmount)
{
	UIBatch* batch = ResolveBatch(batchHandle, "DrawText");
	if (!batch || !ValidateSlotCapacity(*batch, slot, 0, "DrawText"))
	{
		return 0;
	}

	// Stub/unloaded font (see FontResource) - write nothing rather than divide by zero below, matching DrawText.
	if (font.baseSize <= 0 || font.glyphs.empty())
	{
		return 0;
	}

	float scale               = Text::GlyphScale(font, fontSize);
	float atlasWidth          = (float)font.texture.width;
	float atlasHeight         = (float)font.texture.height;
	uint32_t abgr             = PackColor(color);
	bgfx::TextureHandle atlas = {(uint16_t)font.texture.id};

	uint32_t quadIndex    = slot.vertexOffset / 4;
	float penX            = position.x;
	int index             = 0;
	int size              = (int)text.size();
	uint32_t quadsWritten = 0;
	while (index < size)
	{
		int codepointByteCount = 0;
		int codepoint          = Text::GetCodepointNext(&text[index], &codepointByteCount);
		int glyphIndex         = Text::GetGlyphIndex(font, codepoint);
		index += codepointByteCount;

		const Text::Glyph& glyph    = font.glyphs[glyphIndex];
		const Util::Math::Rect& rec = glyph.rec;

		if (codepoint != ' ' && codepoint != '\t')
		{
			// See DrawText's header comment for the full contract - the caller must have already sized slot
			// to fit via AllocateOrResizeSlot. Stop rather than write past the end of cpuVertices if it didn't.
			ASSERT_MSG(quadsWritten < slot.quadCapacity,
			           "DrawText: slot capacity %u exceeded - caller must AllocateOrResizeSlot before DrawText "
			           "when text content grows",
			           slot.quadCapacity);
			if (quadsWritten >= slot.quadCapacity)
			{
				break;
			}

			float dstX                                      = penX + (float)glyph.offsetX * scale;
			float dstY                                      = position.y + (float)glyph.offsetY * scale;
			batch->quadTextures[quadIndex + quadsWritten]   = atlas;
			batch->quadKinds[quadIndex + quadsWritten]      = UIQuadKind::COVERAGE;
			batch->quadZIndex[quadIndex + quadsWritten]     = zIndex;
			batch->quadLive[quadIndex + quadsWritten]       = 1;
			FillQuadVertices(&batch->cpuVertices[slot.vertexOffset + quadsWritten * 4], dstX, dstY, rec.width * scale,
			                 rec.height * scale, rec.x / atlasWidth, rec.y / atlasHeight,
			                 (rec.x + rec.width) / atlasWidth, (rec.y + rec.height) / atlasHeight, abgr, shearAmount);
			++quadsWritten;
		}

		penX += (float)(glyph.advanceX > 0 ? glyph.advanceX : (int)rec.width) * scale;
	}

	batch->dirty = true;
	return quadsWritten;
}

void Struktur::Renderer::UIRenderer::ClearSlotFrom(UIBatchHandle batchHandle, const UIBatchSlot& slot,
                                                   uint32_t fromQuad)
{
	UIBatch* batch = ResolveBatch(batchHandle, "ClearSlotFrom");
	// The range check guards a stale slot from a batch that has since shrunk (see FreeQuadRange) or been destroyed.
	if (!batch || fromQuad >= slot.quadCapacity ||
	    (uint64_t)slot.vertexOffset + (uint64_t)slot.quadCapacity * 4 > batch->cpuVertices.size())
	{
		return;
	}

	uint32_t quadIndex = slot.vertexOffset / 4;
	for (uint32_t quad = fromQuad; quad < slot.quadCapacity; ++quad)
	{
		QuadVertex* vertices = &batch->cpuVertices[slot.vertexOffset + quad * 4];
		vertices[0] = vertices[1] = vertices[2] = vertices[3] = QuadVertex{0.0f, 0.0f, 0.0f, 0.0f, 0};
		batch->quadTextures[quadIndex + quad]   = m_whiteTexture;
		batch->quadKinds[quadIndex + quad]                    = UIQuadKind::TEXTURE;
		batch->quadZIndex[quadIndex + quad]     = 0;
		batch->quadLive[quadIndex + quad]       = 0;
	}
	batch->dirty = true;
}

// --- Batch assignment (see UIRenderer.h's class/method comment) ---

void Struktur::Renderer::UIRenderer::AssignBatches(UI::UIElement* element, UIBatchHandle sharedBatch)
{
	if (!element)
	{
		return;
	}

	UIBatchHandle effectiveBatch = sharedBatch;
	if (element->IsBatchRoot())
	{
		// Created once, then reused on every later AssignBatches pass over this element (rather than minting a
		// fresh batch - and orphaning the old one's GPU buffers - every time).
		if (!element->m_ownBatch.IsValid())
		{
			element->m_ownBatch = CreateBatch();
			// Initial sync only - SetZIndex on an already-assigned batch root must call SetBatchDrawOrder itself
			// (see WrenUI.cpp's setZIndex binding) to update this afterward, same as this class's other
			// "renderer-side state needs an explicit follow-up call" spots (see SetBatchRoot's own comment).
			m_batches[element->m_ownBatch.index].drawOrder = element->GetZIndex();
		}
		effectiveBatch = element->m_ownBatch;
	}

	// A slot's vertexOffset only means anything within the batch it was allocated from. If this element
	// previously belonged to a different batch (e.g. it was re-parented via AddChild into a subtree with a
	// different ambient/own batch than it had before), reusing its old m_batchSlot here would make
	// AllocateOrResizeSlot treat that stale offset as already-valid capacity in effectiveBatch and write
	// straight into whatever unrelated element actually occupies that position there. Release it in the old
	// batch first (clears its quads and frees the space there, same as AllocateOrResizeSlot's own old-region
	// cleanup) and force a fresh allocation instead.
	if (element->m_batch.IsValid() && element->m_batch.index != effectiveBatch.index)
	{
		ReleaseSlot(element->m_batch, element->m_batchSlot);
		element->m_batchSlot = UIBatchSlot{};
	}

	element->m_batch     = effectiveBatch;
	element->m_batchSlot = AllocateOrResizeSlot(effectiveBatch, element->m_batchSlot, element->GetRequiredQuadCount());

	for (const auto& child : element->GetChildren())
	{
		AssignBatches(child.get(), effectiveBatch);
	}
}

#include "SpriteRenderSystem.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Debug/Assertions.h"
#include "Engine/ECS/Component/ParticleEmitter.h"
#include "Engine/ECS/Component/Shader.h"
#include "Engine/ECS/Component/Sprite.h"
#include "Engine/ECS/Component/TileMap.h"
#include "Engine/ECS/Component/Transform.h"
#include "Engine/ECS/System/ShaderSystem.h"
#include "Engine/ECS/System/TransformSystem.h"
#include "Engine/GameContext.h"
#include "Engine/Renderer/GraphicsDevice.h"
#include "Engine/Renderer/SpriteBatchRenderer.h"
#include "Engine/Renderer/TileChunkBuilder.h"
#include "Engine/Resource/FontResource.h"
#include "Engine/Text/Font.h"
#include "Engine/Util/MathUtil.h"
#include "glm/glm.hpp"
#include "glm/gtc/quaternion.hpp."

// How far apart (in pixels of sort y) two row-sorted tile layers' rows on the same row sit, per panel index - small
// enough never to pass a character standing a pixel away, big enough to survive float precision at large y.
static constexpr float kSortedLayerNudge = 0.01f;

// Frees a tile map's chunk buffers as the component is removed (its entity destroyed, or the registry cleared). A
// registry's destructor raises no signals, so this can't run late, after bgfx has shut down.
static void DestroyTileMapChunks(entt::registry& registry, entt::entity entity)
{
	Struktur::Renderer::DestroyTileChunks(registry.get<Struktur::Component::TileMap>(entity).chunks);
}

// The atlas cell `particle` draws this frame: its emitter's sprite animation, played per its animation mode on the
// particle's own age (frame math matches AnimationSystem's - endFrame exclusive, clamped to the last frame).
static int ParticleFrame(const Struktur::Component::ParticleEmitter& emitter,
                         const Struktur::Component::Particle& particle)
{
	using Struktur::Component::ParticleAnimationMode;
	const Struktur::Animation::SpriteAnimation& animation = emitter.animation;
	const int cellCount = emitter.columns * emitter.rows;
	const int start     = std::clamp(static_cast<int>(animation.startFrame), 0, cellCount - 1);
	const int span      = static_cast<int>(animation.endFrame) - start;
	if (emitter.animationMode == ParticleAnimationMode::None || span <= 1)
	{
		return start;
	}

	float progress = 0.0f;  // 0..1 through the animation
	switch (emitter.animationMode)
	{
		case ParticleAnimationMode::Once:
			progress = animation.animationTime > 0.0f ? particle.age / animation.animationTime : 1.0f;
			break;
		case ParticleAnimationMode::Loop:
			progress = animation.animationTime > 0.0f
			               ? std::fmod(particle.age, animation.animationTime) / animation.animationTime
			               : 0.0f;
			break;
		case ParticleAnimationMode::Lifetime:
			progress = particle.lifetime > 0.0f ? particle.age / particle.lifetime : 1.0f;
			break;
		default:
			break;
	}
	int frame = start + static_cast<int>(std::floor(span * std::clamp(progress, 0.0f, 1.0f)));
	return std::clamp(frame, start, std::min(start + span, cellCount) - 1);
}
// Draws a text particle: its text in the emitter's font, centred on the particle, glyph by glyph through the world's
// sprite shader using the font's RGBA atlas (FontResource::GetWorldAtlas - the UI's R8 atlas needs its coverage shader,
// which draws nothing in the world view), outline first so the fill lands on top (SpriteBatchRenderer's sort is
// stable).
static void SubmitParticleText(Struktur::Renderer::SpriteBatchRenderer& spriteRenderer,
                               const Struktur::Component::ParticleEmitter& emitter,
                               Struktur::Resource::FontResource& fontResource,
                               const Struktur::Component::Particle& particle, float scale,
                               const Struktur::Util::Color& color, bgfx::ProgramHandle program,
                               const Struktur::Renderer::CullBounds& cullBounds)
{
	using namespace Struktur;
	const Text::Font& font = fontResource.font;
	if (font.baseSize <= 0 || font.glyphs.empty())
	{
		return;
	}
	const Renderer::TextureHandle atlas = fontResource.GetWorldAtlas();
	if (atlas.width <= 0)
	{
		return;
	}
	const float size       = emitter.fontSize * scale;
	const float glyphScale = Text::GlyphScale(font, size);
	const glm::vec2 extent = Text::MeasureTextEx(font, particle.text, size, 0.0f);
	const glm::vec2 origin{std::round(particle.position.x - extent.x * 0.5f), std::round(particle.position.y - extent.y * 0.5f)};

	// The text is drawn once per pass: the outline as four copies nudged one font pixel each way, then the fill.
	struct TextPass
	{
		glm::vec2 offset;
		Util::Color tint;
	};
	std::vector<TextPass> passes;
	if (emitter.outlineColor.a > 0)
	{
		Util::Color outline = emitter.outlineColor;
		outline.a           = static_cast<unsigned char>(outline.a * (color.a / 255.0f));
		const float px      = glyphScale;  // one font pixel
		passes.push_back({{-px, 0.0f}, outline});
		passes.push_back({{px, 0.0f}, outline});
		passes.push_back({{0.0f, -px}, outline});
		passes.push_back({{0.0f, px}, outline});
	}
	passes.push_back({{0.0f, 0.0f}, color});

	const int length = static_cast<int>(particle.text.size());
	for (const TextPass& pass : passes)
	{
		float penX = origin.x + pass.offset.x;
		int index  = 0;
		while (index < length)
		{
			int byteCount            = 0;
			int codepoint            = Text::GetCodepointNext(&particle.text[index], &byteCount);
			const Text::Glyph& glyph = font.glyphs[Text::GetGlyphIndex(font, codepoint)];
			index += byteCount;
			if (codepoint != ' ' && codepoint != '\t')
			{
				Util::Math::Rect dest{penX + glyph.offsetX * glyphScale,
				                      origin.y + pass.offset.y + glyph.offsetY * glyphScale,
				                      glyph.rec.width * glyphScale, glyph.rec.height * glyphScale};
				spriteRenderer.SubmitSprite(emitter.layer, emitter.orderInLayer, program, nullptr, atlas, glyph.rec,
				                            dest, glm::vec2{0.0f, 0.0f}, 0.0f, pass.tint, false, cullBounds);
			}
			penX += (glyph.advanceX > 0 ? glyph.advanceX : glyph.rec.width) * glyphScale;
		}
	}
}

void Struktur::System::SpriteRenderSystem::Update(GameContext& context)
{
	entt::registry& registry               = context.GetRegistry();
	Renderer::SpriteBatchRenderer& spriteRenderer = context.GetSpriteBatchRenderer();
	TransformSystem& transformSystem       = context.GetSystemManager().GetSystem<TransformSystem>();
	ShaderSystem& shaderSystem             = context.GetSystemManager().GetSystem<ShaderSystem>();
	// Resolved here rather than inside SpriteBatchRenderer - it only needs the resulting bgfx handle to sort/batch
	// by, not the entt::entity or Component::Shader that produced it (see SpriteBatchRenderer::SubmitSprite).
	bgfx::ProgramHandle defaultProgram = context.GetGraphicsDevice().GetDefaultSpriteProgram();

	{
		Renderer::CullBounds cullBounds = Renderer::SpriteBatchRenderer::ComputeCullBounds(context);
		spriteRenderer.Clear();

		{
			auto view = registry.view<Component::TileMap, Component::Transform>(entt::exclude<Inactive>);
			for (const auto& [entity, tileMap, transform] : view.each())
			{
				Resource::TextureResource* texture = tileMap.texture.Get();
				if (!texture)
				{
					continue;
				}

				if (!texture->IsGpuReady())
				{
					texture->LoadToGpu(context);
				}

				glm::vec3 worldPosition = transformSystem.GetWorldPosition(context, entity);

				// Tilemaps are treated as static once placed: chunks are built once (from world-space tile
				// positions baked in up front) and cached on the component, rather than every tile being
				// walked and resubmitted every frame - see the chunking design discussion for why.
				if (!tileMap.chunksBuilt)
				{
					// Connected where the buffers are made; connecting again only replaces the same connection.
					registry.on_destroy<Component::TileMap>().connect<&DestroyTileMapChunks>();
					// A rebuild (chunksBuilt set back to false) frees the old buffers first.
					Renderer::DestroyTileChunks(tileMap.chunks);
					tileMap.chunks      = Renderer::BuildTileChunks(tileMap.gridTiles, tileMap.tileSize,
					                                                glm::vec2(worldPosition.x, worldPosition.y),
					                                                texture->GetWidth(), texture->GetHeight(),
					                                                tileMap.rowSorted);
					tileMap.chunksBuilt = true;
				}

				// Resolved from the tilemap's own entity (not entt::null) so a Component::Shader on the tilemap
				// actually takes effect - all of a tilemap's chunks share this one resolve since they're all the
				// same entity's shader, just different cached mesh ranges.
				bgfx::ProgramHandle program     = shaderSystem.ResolveProgram(context, entity, defaultProgram);
				const Component::Shader* shader = registry.try_get<Component::Shader>(entity);
				for (const Renderer::TileChunk& chunk : tileMap.chunks)
				{
					// A row-sorted map's rows y-sort with the entities by their bottom edge; orderInLayer (minus the
					// layer's panel index) only nudges it so two sorted layers keep their panel order on the same row.
					float orderInLayer =
					    tileMap.rowSorted ? chunk.sortY + tileMap.orderInLayer * kSortedLayerNudge : tileMap.orderInLayer;
					spriteRenderer.SubmitChunk(tileMap.layer, orderInLayer, program, shader, chunk,
					                           texture->GetHandle(), cullBounds);
				}
			}
		}
		{
			auto view = registry.view<Component::Sprite, Component::Transform>(entt::exclude<Inactive>);
			for (const auto& [entity, sprite, transform] : view.each())
			{
				Resource::TextureResource* texture = sprite.texture.Get();
				if (!texture)
				{
					continue;
				}

				if (!texture->IsGpuReady())
				{
					texture->LoadToGpu(context);
				}

				glm::vec3 worldPosition = transformSystem.GetWorldPosition(context, entity);
				glm::quat worldRotation = transformSystem.GetWorldRotation(context, entity);
				glm::vec3 worldScale    = transformSystem.GetWorldScale(context, entity);

				int imageWidth  = texture->GetWidth();
				int imageHeight = texture->GetHeight();
				float angleZ    = Struktur::Util::Math::AngleZFromQuat(worldRotation);
				int index       = sprite.index;

				ASSERT_MSG(sprite.columns > 0, "Sprite needs to have at least one column");
				ASSERT_MSG(sprite.rows > 0, "Sprite needs to have at least one row");

				glm::vec2 size = glm::vec2(imageWidth / sprite.columns, imageHeight / sprite.rows);
				int x          = (index % sprite.columns) * size.x;
				int y          = std::floor(index / sprite.columns) * size.y;

				Util::Math::Rect sourceRec{(float)x, (float)y, size.x, size.y};

				// This stops a little of the next sprite in the sprite sheet from showing due to rounding error in
				// the GPU - applied before the flip below (while width/height are still guaranteed positive) so
				// it always insets both edges inward, regardless of flip direction.
				sourceRec.x += 0.0001f;
				sourceRec.y += 0.0001f;
				sourceRec.width -= 0.0002f;
				sourceRec.height -= 0.0002f;

				// Flip in place, not just negate width/height: the source rect's extent must stay [x, x+width]
				// (same frame), just sampled in reverse - negating width alone shifts the whole extent one
				// frame-width to the side instead (u1 = x+width becomes x-width), so what actually renders is
				// the NEXT/PREVIOUS frame in the sheet, mirrored, rather than the selected frame mirrored in
				// place. Shifting x by width first keeps the covered extent identical. Mirrors
				// TileChunkBuilder's identical fix for tile flipping.
				if (sprite.flipped == Renderer::FlipBit::HORIZONTAL || sprite.flipped == Renderer::FlipBit::BOTH)
				{
					sourceRec.x += sourceRec.width;
					sourceRec.width = -sourceRec.width;
				}
				if (sprite.flipped == Renderer::FlipBit::VERTICAL || sprite.flipped == Renderer::FlipBit::BOTH)
				{
					sourceRec.y += sourceRec.height;
					sourceRec.height = -sourceRec.height;
				}

				Util::Math::Rect destRec{::round(worldPosition.x * 2) / 2, ::round(worldPosition.y * 2) / 2,
				                         size.x * worldScale.x, size.y * worldScale.x};
				glm::vec2 offset{sprite.offset.x, sprite.offset.y};

				float orderInLayer = sprite.orderInLayer;
				if (sprite.layer == World::RenderLayer::Entities)
				{
					// y-sort by the feet, against each other and against row-sorted tile maps' rows
					orderInLayer += worldPosition.y;
				}

				bgfx::ProgramHandle program     = shaderSystem.ResolveProgram(context, entity, defaultProgram);
				const Component::Shader* shader = registry.try_get<Component::Shader>(entity);
				spriteRenderer.SubmitSprite(sprite.layer, orderInLayer, program, shader, texture->GetHandle(),
				                            sourceRec, destRec, offset, glm::degrees(angleZ), sprite.color, false,
				                            cullBounds);
			}
		}

		// Particles - System::ParticleSystem (an update system, so it's already run this frame) owns spawning
		// and simulating each Component::ParticleEmitter's pool; this just turns every currently-alive particle
		// into a sprite submission, reusing the exact same texture-atlas frame math as Component::Sprite above
		// (see ParticleEmitter's own comment for why rendering lives here instead of in ParticleSystem).
		{
			// No Component::Transform needed here (unlike the sprite loop above) - particle.position is already
			// absolute world space, computed once at spawn time from the emitter's world position and integrated
			// there ever since by System::ParticleSystem (which does need Transform, for that spawn-time read).
			auto view = registry.view<Component::ParticleEmitter>(entt::exclude<Inactive>);
			for (const auto& [entity, emitter] : view.each())
			{
				Resource::TextureResource* texture = emitter.texture.Get();
				Resource::FontResource* font       = emitter.font.Get();
				if (!texture && !font)
				{
					continue;
				}
				if (font && !font->IsGpuReady())
				{
					font->LoadToGpu(context);
				}
				if (texture && !texture->IsGpuReady())
				{
					texture->LoadToGpu(context);
				}

				int imageWidth  = texture ? texture->GetWidth() : 1;
				int imageHeight = texture ? texture->GetHeight() : 1;

				ASSERT_MSG(emitter.columns > 0, "ParticleEmitter needs to have at least one column");
				ASSERT_MSG(emitter.rows > 0, "ParticleEmitter needs to have at least one row");
				glm::vec2 frameSize = glm::vec2(imageWidth / emitter.columns, imageHeight / emitter.rows);

				Util::Math::Rect sourceRec{0.0f, 0.0f, frameSize.x, frameSize.y};

				bgfx::ProgramHandle program     = shaderSystem.ResolveProgram(context, entity, defaultProgram);
				const Component::Shader* shader = registry.try_get<Component::Shader>(entity);

				for (const Component::Particle& particle : emitter.particles)
				{
					if (!particle.alive)
					{
						continue;
					}

					float t              = particle.age / particle.lifetime;
					if (!particle.text.empty())
					{
						if (font)
						{
							float textScale = Util::Math::Lerp(emitter.startScale, emitter.endScale, t);
							Util::Color textColor =
							    Util::Color(glm::mix(glm::vec4(particle.startColor), glm::vec4(particle.endColor), t));
							SubmitParticleText(spriteRenderer, emitter, *font, particle, textScale, textColor,
							                   defaultProgram, cullBounds);
						}
						continue;
					}
					if (!texture)
					{
						continue;
					}
					int frame            = ParticleFrame(emitter, particle);
					sourceRec.x          = static_cast<float>(frame % emitter.columns) * frameSize.x;
					sourceRec.y          = static_cast<float>(frame / emitter.columns) * frameSize.y;
					float scale          = Util::Math::Lerp(emitter.startScale, emitter.endScale, t);
					Util::Color color    = Util::Color(glm::mix(glm::vec4(particle.startColor), glm::vec4(particle.endColor), t));
					Util::Math::Rect destRec{::round(particle.position.x * 2) / 2, ::round(particle.position.y * 2) / 2,
					                         frameSize.x * scale, frameSize.y * scale};
					glm::vec2 origin{destRec.width * 0.5f, destRec.height * 0.5f};  // rotate/scale about center

					spriteRenderer.SubmitSprite(emitter.layer, emitter.orderInLayer, program, shader,
					                            texture->GetHandle(), sourceRec, destRec, origin,
					                            glm::degrees(particle.rotation), color, emitter.additive, cullBounds);
				}
			}
		}

		spriteRenderer.Flush(context);
	}
}

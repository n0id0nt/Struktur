#pragma once

#include "Engine/Renderer/UIRenderer.h"
#include "Engine/UI/UIElement.h"

namespace Struktur
{
namespace UI
{
//=============================================================================
// UIBackdrop - shows the game's picture, blurred, inside the element's rect with rounded corners: frosted glass for
// a panel (put it under the panel's own translucent art), or over the whole screen behind a menu. SetLens adds a
// bend and two tinted fringes towards the screen's edges (BackdropLens::sharp puts them on the unblurred picture),
// and SetFadeIn eases the whole thing in.
//
// It blurs what the game drew, not other UI. The blur's strength and the fringe colours are shared by all
// backdrops (see Renderer::UIRenderer::SetBackdropLook).
//=============================================================================
class UIBackdrop : public UIElement
{
public:
	UIBackdrop(const glm::vec2& absolutePosition, const glm::vec2& relativePosition, const glm::vec2& absoluteSize,
	           const glm::vec2& relativeSize);
	~UIBackdrop() override = default;

	void SetCornerRadius(float cornerRadius);
	float GetCornerRadius() const
	{
		return m_cornerRadius;
	}
	void SetLens(const Renderer::BackdropLens& lens);
	const Renderer::BackdropLens& GetLens() const
	{
		return m_lens;
	}
	// Seconds to fade in from when the element is first drawn, on unscaled time. 0 (the default): at once.
	void SetFadeIn(float seconds);
	float GetFadeIn() const
	{
		return m_fadeSeconds;
	}

	void Update(GameContext& context) override;
	void Render(GameContext& context) override;
	uint32_t GetRequiredQuadCount() const override
	{
		return 1;
	}

private:
	Renderer::BackdropLens m_lens;
	float m_cornerRadius = 0.0f;
	float m_fadeSeconds  = 0.0f;
	float m_progress     = 0.0f;  // 0..1 of the fade, as last drawn
	double m_startTime   = -1.0;
};
}  // namespace UI
}  // namespace Struktur

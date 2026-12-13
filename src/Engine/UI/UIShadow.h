#pragma once

#include "Engine/UI/UIElement.h"

namespace Struktur
{
namespace UI
{
//=============================================================================
// UIShadow - a rounded box in one colour whose edge fades out like a Gaussian blur: a drop shadow or a soft glow,
// placed behind whatever it shades. The element's own rect is the box; the soft edge reaches about twice sigma past
// it on every side.
//
// The edge is worked out per pixel by a shader (fs_uiShadow.sc), so there is no texture and no blur pass.
//=============================================================================
class UIShadow : public UIElement
{
public:
	UIShadow(const glm::vec2& absolutePosition, const glm::vec2& relativePosition, const glm::vec2& absoluteSize,
	         const glm::vec2& relativeSize);
	~UIShadow() override = default;

	void SetColor(const Util::Color& color);
	const Util::Color& GetColor() const
	{
		return m_color;
	}
	// cornerRadius and sigma (the softness, a Gaussian's standard deviation) are in UI pixels.
	void SetShape(float cornerRadius, float sigma);
	float GetCornerRadius() const
	{
		return m_cornerRadius;
	}
	float GetSigma() const
	{
		return m_sigma;
	}

	void Update(GameContext& context) override;
	void Render(GameContext& context) override;
	uint32_t GetRequiredQuadCount() const override
	{
		return 1;
	}

private:
	Util::Color m_color{0, 0, 0, 128};
	float m_cornerRadius = 0.0f;
	float m_sigma        = 8.0f;
};
}  // namespace UI
}  // namespace Struktur

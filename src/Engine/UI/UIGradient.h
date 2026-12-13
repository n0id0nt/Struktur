#pragma once

#include <vector>

#include "Engine/UI/UIElement.h"

namespace Struktur
{
namespace UI
{
// One colour along a UIGradient: position runs 0..1 from the left edge (or the top, when vertical).
struct GradientStop
{
	float position;
	Util::Color color;
};

//=============================================================================
// UIGradient - a rect filled with a linear gradient through any number of colour stops (up to kMaxStops), left to
// right or top to bottom. Alpha is interpolated with the colour, so a stop can fade out. The area before the first
// stop takes its colour, as does the area after the last. Two stops at one position make a hard edge.
//
// Drawn as one quad per pair of neighbouring stops, coloured per vertex - no shader or texture of its own.
//=============================================================================
class UIGradient : public UIElement
{
public:
	static constexpr uint32_t kMaxStops = 16;

	UIGradient(const glm::vec2& absolutePosition, const glm::vec2& relativePosition, const glm::vec2& absoluteSize,
	           const glm::vec2& relativeSize);

	// Positions are clamped to 0..1 and the stops sorted by them. Stops past kMaxStops are dropped with a warning.
	// With no stops nothing is drawn.
	void SetStops(std::vector<GradientStop> stops);
	const std::vector<GradientStop>& GetStops() const
	{
		return m_stops;
	}

	// false (the default): left to right. true: top to bottom.
	void SetVertical(bool vertical)
	{
		m_vertical    = vertical;
		m_visualDirty = true;
	}
	bool IsVertical() const
	{
		return m_vertical;
	}

	void Update(GameContext& context) override;
	void Render(GameContext& context) override;

	// One quad between each pair of stops, plus one before the first and one after the last.
	uint32_t GetRequiredQuadCount() const override
	{
		return kMaxStops + 1;
	}

private:
	std::vector<GradientStop> m_stops;
	bool m_vertical = false;
};
}  // namespace UI
}  // namespace Struktur

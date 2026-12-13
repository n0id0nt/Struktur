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
// SetRepeat turns the stops into a tile repeated along the gradient, and SetScroll slides it.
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

	// 0 (the default): the stops span the whole rect. Above 0: they describe one tile that many pixels long, repeated
	// along the gradient.
	void SetRepeat(float length);
	float GetRepeat() const
	{
		return m_repeat;
	}

	// Slides a repeating gradient towards the right (or down) at `speed` pixels a second, starting `offset` pixels
	// along. It runs on unscaled time, so it keeps moving while the game is paused, and elements with the same speed
	// and offset stay in step. Does nothing without SetRepeat.
	void SetScroll(float speed, float offset);
	float GetScrollSpeed() const
	{
		return m_scrollSpeed;
	}
	float GetScrollOffset() const
	{
		return m_scrollOffset;
	}

	void Update(GameContext& context) override;
	void Render(GameContext& context) override;

	// One quad between each pair of stops, plus one before the first and one after the last. A repeating gradient
	// with more pieces than this grows its slot when it draws.
	uint32_t GetRequiredQuadCount() const override
	{
		return kMaxStops + 1;
	}

private:
	// One quad's worth of gradient, in pixels along its axis.
	struct Segment
	{
		float from;
		float to;
		Util::Color fromColor;
		Util::Color toColor;
	};

	// Fills m_segments with the pieces that fall inside a rect `length` pixels long.
	void BuildSegments(float length);

	std::vector<GradientStop> m_stops;
	std::vector<Segment> m_segments;  // kept to save allocating every frame while scrolling
	bool m_vertical      = false;
	float m_repeat       = 0.0f;
	float m_scrollSpeed  = 0.0f;
	float m_scrollOffset = 0.0f;
	float m_shift        = 0.0f;  // where the repeating tile starts now, 0..m_repeat
};
}  // namespace UI
}  // namespace Struktur

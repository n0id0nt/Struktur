#include "UIGradient.h"

#include <algorithm>
#include <cmath>

#include "Engine/GameContext.h"
#include "Engine/Renderer/UIRenderer.h"

// However small the repeat, a gradient draws no more pieces than this.
static constexpr size_t kMaxQuads = 512;

static Struktur::Util::Color BlendColors(const Struktur::Util::Color& from, const Struktur::Util::Color& to, float part)
{
	const glm::vec4 blended = glm::mix(glm::vec4(from), glm::vec4(to), std::clamp(part, 0.0f, 1.0f));
	return Struktur::Util::Color(glm::round(blended));
}

static bool IsEarlierStop(const Struktur::UI::GradientStop& first, const Struktur::UI::GradientStop& second)
{
	return first.position < second.position;
}

Struktur::UI::UIGradient::UIGradient(const glm::vec2& absolutePosition, const glm::vec2& relativePosition,
                                     const glm::vec2& absoluteSize, const glm::vec2& relativeSize)
    : UIElement(absolutePosition, relativePosition, absoluteSize, relativeSize)
{
	m_focusable = false;
}

void Struktur::UI::UIGradient::SetStops(std::vector<GradientStop> stops)
{
	if (stops.size() > kMaxStops)
	{
		DEBUG_WARNING("UIGradient: %zu stops given, only the first %u are used", stops.size(), kMaxStops);
		stops.resize(kMaxStops);
	}
	for (GradientStop& stop : stops)
	{
		stop.position = std::clamp(stop.position, 0.0f, 1.0f);
	}
	// Stable, so two stops at one position keep the order they were given in (a hard edge reads the right way).
	std::stable_sort(stops.begin(), stops.end(), IsEarlierStop);
	m_stops       = std::move(stops);
	m_visualDirty = true;
}

void Struktur::UI::UIGradient::SetRepeat(float length)
{
	m_repeat      = length > 0.0f ? std::max(length, 1.0f) : 0.0f;
	m_shift       = 0.0f;
	m_visualDirty = true;
}

void Struktur::UI::UIGradient::SetScroll(float speed, float offset)
{
	m_scrollSpeed  = speed;
	m_scrollOffset = offset;
	m_visualDirty  = true;
}

void Struktur::UI::UIGradient::Update(GameContext& context)
{
	if (m_repeat > 0.0f)
	{
		const double travelled = context.GetTimeSystem().unscaledTime * m_scrollSpeed + m_scrollOffset;
		float shift            = static_cast<float>(std::fmod(travelled, static_cast<double>(m_repeat)));
		if (shift < 0.0f)
		{
			shift += m_repeat;
		}
		if (shift != m_shift)
		{
			m_shift       = shift;
			m_visualDirty = true;
		}
	}
	UpdateChildren(context);
}

void Struktur::UI::UIGradient::BuildSegments(float length)
{
	m_segments.clear();
	if (m_stops.empty() || length <= 0.0f)
	{
		return;
	}

	const float tile = m_repeat > 0.0f ? m_repeat : length;
	// The first tile starts at or before the rect's near edge, so scrolling never leaves a gap there.
	for (float tileStart = m_repeat > 0.0f ? m_shift - tile : 0.0f; tileStart < length; tileStart += tile)
	{
		GradientStop previous{0.0f, m_stops.front().color};
		for (size_t i = 0; i <= m_stops.size(); ++i)
		{
			const GradientStop next = i < m_stops.size() ? m_stops[i] : GradientStop{1.0f, m_stops.back().color};
			const float from        = tileStart + previous.position * tile;
			const float to          = tileStart + next.position * tile;
			const float clippedFrom = std::max(from, 0.0f);
			const float clippedTo   = std::min(to, length);
			if (clippedTo > clippedFrom && m_segments.size() < kMaxQuads)
			{
				const float span = to - from;
				m_segments.push_back({clippedFrom, clippedTo,
				                      BlendColors(previous.color, next.color, (clippedFrom - from) / span),
				                      BlendColors(previous.color, next.color, (clippedTo - from) / span)});
			}
			previous = next;
		}
	}
}

void Struktur::UI::UIGradient::Render(GameContext& context)
{
	if (m_visualDirty)
	{
		Renderer::UIRenderer& renderer = context.GetUIRenderer();
		BuildSegments(m_vertical ? m_bounds.height : m_bounds.width);
		const uint32_t quadCount = static_cast<uint32_t>(m_segments.size());
		if (quadCount > m_batchSlot.quadCapacity)
		{
			m_batchSlot = renderer.AllocateOrResizeSlot(m_batch, m_batchSlot, quadCount);
		}
		for (uint32_t quad = 0; quad < quadCount; ++quad)
		{
			const Segment& segment = m_segments[quad];
			Util::Math::Rect rect  = m_bounds;
			if (m_vertical)
			{
				rect.y += segment.from;
				rect.height = segment.to - segment.from;
			}
			else
			{
				rect.x += segment.from;
				rect.width = segment.to - segment.from;
			}
			renderer.DrawGradientRect(m_batch, m_batchSlot, quad, rect, segment.fromColor, segment.toColor, m_vertical,
			                          GetZIndex());
		}
		// Quads a longer list of stops, or an earlier scroll position, used last time.
		renderer.ClearSlotFrom(m_batch, m_batchSlot, quadCount);
		m_visualDirty = false;
	}

	RenderChildren(context);
}

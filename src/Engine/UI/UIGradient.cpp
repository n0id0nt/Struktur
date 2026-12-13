#include "UIGradient.h"

#include <algorithm>

#include "Engine/GameContext.h"
#include "Engine/Renderer/UIRenderer.h"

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

void Struktur::UI::UIGradient::Update(GameContext& context)
{
	UpdateChildren(context);
}

void Struktur::UI::UIGradient::Render(GameContext& context)
{
	if (m_visualDirty)
	{
		Renderer::UIRenderer& renderer = context.GetUIRenderer();
		uint32_t quad                  = 0;
		if (!m_stops.empty())
		{
			GradientStop previous{0.0f, m_stops.front().color};
			for (size_t i = 0; i <= m_stops.size(); ++i)
			{
				const GradientStop next = i < m_stops.size() ? m_stops[i] : GradientStop{1.0f, m_stops.back().color};
				const float length      = next.position - previous.position;
				if (length > 0.0f)
				{
					Util::Math::Rect rect = m_bounds;
					if (m_vertical)
					{
						rect.y += m_bounds.height * previous.position;
						rect.height = m_bounds.height * length;
					}
					else
					{
						rect.x += m_bounds.width * previous.position;
						rect.width = m_bounds.width * length;
					}
					renderer.DrawGradientRect(m_batch, m_batchSlot, quad, rect, previous.color, next.color, m_vertical,
					                          GetZIndex());
					++quad;
				}
				previous = next;
			}
		}
		// Quads a longer list of stops used last time.
		renderer.ClearSlotFrom(m_batch, m_batchSlot, quad);
		m_visualDirty = false;
	}

	RenderChildren(context);
}

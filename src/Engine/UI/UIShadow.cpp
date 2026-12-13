#include "UIShadow.h"

#include <algorithm>

#include "Engine/GameContext.h"
#include "Engine/Renderer/UIRenderer.h"

Struktur::UI::UIShadow::UIShadow(const glm::vec2& absolutePosition, const glm::vec2& relativePosition,
                                 const glm::vec2& absoluteSize, const glm::vec2& relativeSize)
    : UIElement(absolutePosition, relativePosition, absoluteSize, relativeSize)
{
	m_focusable = false;
}

void Struktur::UI::UIShadow::SetColor(const Util::Color& color)
{
	m_color       = color;
	m_visualDirty = true;
}

void Struktur::UI::UIShadow::SetShape(float cornerRadius, float sigma)
{
	m_cornerRadius = std::max(cornerRadius, 0.0f);
	m_sigma        = std::max(sigma, 0.0f);
	m_visualDirty  = true;
}

void Struktur::UI::UIShadow::Update(GameContext& context)
{
	UpdateChildren(context);
}

void Struktur::UI::UIShadow::Render(GameContext& context)
{
	if (m_visualDirty)
	{
		context.GetUIRenderer().DrawSoftRect(m_batch, m_batchSlot, m_bounds, m_cornerRadius, m_sigma, m_color,
		                                     GetZIndex());
		m_visualDirty = false;
	}

	RenderChildren(context);
}

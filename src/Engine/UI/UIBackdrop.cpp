#include "UIBackdrop.h"

#include <algorithm>

#include "Engine/GameContext.h"

Struktur::UI::UIBackdrop::UIBackdrop(const glm::vec2& absolutePosition, const glm::vec2& relativePosition,
                                     const glm::vec2& absoluteSize, const glm::vec2& relativeSize)
    : UIElement(absolutePosition, relativePosition, absoluteSize, relativeSize)
{
	m_focusable = false;
}

void Struktur::UI::UIBackdrop::SetCornerRadius(float cornerRadius)
{
	m_cornerRadius = std::max(cornerRadius, 0.0f);
	m_visualDirty  = true;
}

void Struktur::UI::UIBackdrop::SetLens(const Renderer::BackdropLens& lens)
{
	m_lens        = lens;
	m_visualDirty = true;
}

void Struktur::UI::UIBackdrop::SetFadeIn(float seconds)
{
	m_fadeSeconds = std::max(seconds, 0.0f);
	m_startTime   = -1.0;
	m_visualDirty = true;
}

void Struktur::UI::UIBackdrop::Update(GameContext& context)
{
	UpdateChildren(context);
}

void Struktur::UI::UIBackdrop::Render(GameContext& context)
{
	Renderer::UIRenderer& renderer = context.GetUIRenderer();
	renderer.RequestBackdrop();

	const double now = context.GetTimeSystem().unscaledTime;
	if (m_startTime < 0.0)
	{
		m_startTime = now;
	}
	const float progress =
	    m_fadeSeconds > 0.0f ? std::clamp(static_cast<float>(now - m_startTime) / m_fadeSeconds, 0.0f, 1.0f) : 1.0f;
	if (progress != m_progress)
	{
		m_progress    = progress;
		m_visualDirty = true;
	}

	if (m_visualDirty)
	{
		Renderer::BackdropLens lens = m_lens;
		lens.fringe *= m_progress;
		lens.bend *= m_progress;
		renderer.DrawBackdropRect(m_batch, m_batchSlot, m_bounds, m_cornerRadius, m_progress, lens, GetZIndex());
		m_visualDirty = false;
	}

	RenderChildren(context);
}

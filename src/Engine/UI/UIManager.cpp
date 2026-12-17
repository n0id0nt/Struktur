#include "UIManager.h"

#include "Engine/GameContext.h"

Struktur::UI::UIManager::UIManager()
    : m_focusedElement(nullptr),
      m_hoveredElement(nullptr),
      m_capturingInput(false),
      m_focusJustChanged(false),
      m_hoveredJustChanged(false)
{
	m_focusNavigator = std::make_unique<FocusNavigator>();
}

Struktur::UI::UIElement* Struktur::UI::UIManager::AddElement(std::unique_ptr<UIElement> element)
{
	if (element)
	{
		UIElement* ptr = element.get();
		m_elements.push_back(std::move(element));

		// Full-tree attach, not just the root - the tree is almost always built (AddChild'd together) before its
		// root is ever handed here, so this is what actually picks up every already-focusable descendant (see
		// UIElement::AttachToManager's own comment). Mirrors RemoveElement's own recursive teardown walk below.
		ptr->ForEachRecursive([this](UIElement* elem) { elem->AttachToManager(this); });

		return ptr;
	}
	return nullptr;
}

void Struktur::UI::UIManager::RemoveElement(GameContext& context, UIElement* element)
{
	if (!element)
	{
		return;
	}

	// Dispose recurses into every child itself and, per-node, calls OnElementDisposed (below) - that single
	// walk now covers what used to be a separate ForEachRecursive pass here just for focus/hover bookkeeping.
	element->Dispose(context);

	std::erase_if(m_elements, [element](const std::unique_ptr<UIElement>& ptr) { return ptr.get() == element; });
}

void Struktur::UI::UIManager::OnElementDisposed(UIElement* element)
{
	if (m_focusedElement == element)
	{
		m_focusedElement = nullptr;
	}
	if (m_hoveredElement == element)
	{
		m_hoveredElement = nullptr;
	}
	m_focusNavigator->UnregisterElement(element);
}

void Struktur::UI::UIManager::Update(GameContext& context)
{
	m_focusNavigator->Update(context);

	// Update all elements
	for (auto& element : m_elements)
	{
		if (element->IsVisible() && element->IsEnabled())
		{
			element->Update(context);
		}
	}

	HandleInput(context);
	// Process change in focus
	if (m_focusJustChanged)
	{
		m_focusNavigator->SetFocus(context, m_focusedElement);
		m_focusJustChanged = false;
	}
}

// The front-most focusable element found so far in one tree, and where it draws.
struct HitElement
{
	Struktur::UI::UIElement* element = nullptr;
	int batchZ                       = 0;
	int z                            = 0;
};

// Front-most follows the draw order: the batch's z (its batch root's), then the element's own z, then tree order.
static void FindFocusableAt(Struktur::UI::UIElement* element, const glm::vec2& point, int batchZ, HitElement& best)
{
	if (!element->IsVisible() || !element->IsEnabled())
	{
		return;
	}
	if (element->IsBatchRoot())
	{
		batchZ = element->GetZIndex();
	}
	const bool inside = element->IsPointInside(point);
	if (inside && element->IsFocusable())
	{
		const int z = element->GetZIndex();
		if (!best.element || batchZ > best.batchZ || (batchZ == best.batchZ && z >= best.z))
		{
			best = HitElement{element, batchZ, z};
		}
	}
	// Children scrolled or clipped out of sight can't be pointed at.
	if (!inside && element->ClipsChildren())
	{
		return;
	}
	for (const auto& child : element->GetChildren())
	{
		FindFocusableAt(child.get(), point, batchZ, best);
	}
}

Struktur::UI::UIElement* Struktur::UI::UIManager::GetElementAt(const glm::vec2& position) const
{
	// The front-most root with something under the point wins: a focusable element inside it, or else the root itself,
	// so an overlay stops the pointer reaching the screen behind it. Equal z: the one added later is in front.
	UIElement* hit = nullptr;
	int hitRootZ   = 0;
	for (const auto& root : m_elements)
	{
		if (!root->IsVisible() || !root->IsEnabled() || (hit && root->GetZIndex() < hitRootZ))
		{
			continue;
		}
		HitElement focusable;
		FindFocusableAt(root.get(), position, root->GetZIndex(), focusable);
		if (focusable.element)
		{
			hit      = focusable.element;
			hitRootZ = root->GetZIndex();
		}
		else if (root->IsPointInside(position))
		{
			hit      = root.get();
			hitRootZ = root->GetZIndex();
		}
	}
	return hit;
}

void Struktur::UI::UIManager::Clear(GameContext& context)
{
	m_focusNavigator->Clear(context);
	m_focusedElement = nullptr;
	m_hoveredElement = nullptr;
	for (auto& element : m_elements)
	{
		element->Dispose(context);
	}
	m_elements.clear();
}

void Struktur::UI::UIManager::Render(GameContext& context)
{
	// UIRenderSystem already set UIViewId's own screen-space ortho projection for this frame (see
	// UIRenderer::SetupView).

	// No z-index sort here - every element in m_elements is a batch root with its own batch (see
	// UIManager::AddElement/wren_UIManagerAddUIElement), and cross-batch draw order is UIBatch::drawOrder's job
	// (set from this element's z-index - see UIRenderer::AssignBatches/SetBatchDrawOrder), not this call order.
	for (auto& element : m_elements)
	{
		if (element->IsVisible())
		{
			element->Render(context);
		}
		else
		{
			// A hidden root's quads stay in its batch and Flush() keeps drawing them - RenderHidden
			// zeroes the hidden subtree's slots (once, on the dirty pass SetVisible triggers).
			element->RenderHidden(context);
		}
	}
}

Struktur::UI::FocusNavigator* Struktur::UI::UIManager::GetFocusNavigator() const
{
	return m_focusNavigator.get();
}

const std::vector<std::unique_ptr<Struktur::UI::UIElement>>& Struktur::UI::UIManager::GetElements() const
{
	return m_elements;
}

void Struktur::UI::UIManager::SetFocus(UIElement* element)
{
	m_focusedElement   = element;
	m_focusJustChanged = true;
}

void Struktur::UI::UIManager::HandleInput(GameContext& context)
{
	Input::Input& input = context.GetInput();
	const glm::vec2 pointer = input.GetPointerPosition();

	// Handle pointer hover - Input::GetPointerPosition() is one unified coordinate regardless of whether it's
	// currently driven by the real mouse or an active touch (see Input::GetPointerPosition's own comment), so
	// this needs no separate touch-handling branch here.
	UIElement* elementUnderPointer = GetElementAt(pointer);
	if (elementUnderPointer != m_hoveredElement)
	{
		m_hoveredElement = elementUnderPointer;
		if (m_hoveredElement)
		{
			m_hoveredElement->OnHover(context, pointer);
		}
	}

	// Moving the pointer onto something focusable focuses it, so it highlights like it does with keys or a pad. Only
	// on movement: a resting mouse must not take focus back from keyboard navigation.
	if (input.HasPointerMoved() && m_hoveredElement && m_hoveredElement->IsFocusable() &&
	    m_focusNavigator->GetCurrentFocus() != m_hoveredElement)
	{
		m_focusedElement = m_hoveredElement;
		m_focusNavigator->SetFocus(context, m_hoveredElement);
	}

	// Handle pointer click - focuses AND activates the hovered element right here, in one motion, rather than
	// relying on the "Handle activation" block below: UIAccept's bindings include the pointer's primary button
	// (see InputConfig.json/Input::RegisterDefaultUIBindings) precisely so a click activates the same way
	// Space/Enter/GamepadA does, but that block only knows about *focus*, not hover - it has no way to tell a
	// legitimate click on the focused element apart from a click anywhere else on screen (empty space, or a
	// completely different, unfocused button) releasing the same physical mouse button. Activating here,
	// gated by m_hoveredElement (bounds-checked against the actual pointer position via GetElementAt above),
	// is the only place that distinction is actually known. `pointerJustReleased` below tells the "Handle
	// activation" block to skip UIAccept entirely for this frame's pointer release, whether or not anything was
	// hovered - a click on empty space must not fall through and activate whatever unrelated element still has
	// focus.
	bool pointerJustReleased = input.IsPointerButtonJustReleased(Input::Input::PointerButton::Primary);
	if (pointerJustReleased && m_hoveredElement && m_hoveredElement->IsFocusable())
	{
		m_focusedElement = m_hoveredElement;
		m_focusNavigator->SetFocus(context, m_hoveredElement);
		m_hoveredElement->OnActivate(context);
	}

	// Handle keyboard navigation
	// float tabAxis = input.GetInputAxis("UITab");
	// if (tabAxis == 0.0f)
	//{
	//    if (tabAxis > 0)
	//    {
	//        m_focusNavigator->NavigateToPrevious();
	//    }
	//    else
	//    {
	//        m_focusNavigator->NavigateToNext();
	//    }
	//}

	// Handle arrow key navigation
	glm::vec2 inputDir = input.GetInputAxis2("UIDir");
	if (inputDir != glm::vec2())
	{
		NavigationDirection navigationDirection = NavigationDirection::UP;
		if (inputDir.y > 0.0f)
		{
			navigationDirection = NavigationDirection::UP;
		}
		else if (inputDir.y < 0.0f)
		{
			navigationDirection = NavigationDirection::DOWN;
		}
		else if (inputDir.x < 0.0f)
		{
			navigationDirection = NavigationDirection::LEFT;
		}
		else if (inputDir.x > 0.0f)
		{
			navigationDirection = NavigationDirection::RIGHT;
		}
		if (m_focusNavigator->NavigateDirection(context, navigationDirection))
		{
			SetFocus(m_focusNavigator->GetCurrentFocus());
		}
	}

	// Handle activation - keyboard/gamepad only. A pointer-driven UIAccept release was already handled above,
	// gated by hover; skip it here too (pointerJustReleased, regardless of whether anything was hovered) so a
	// click that lands on empty space - or on a different, unfocused element - can't fall through and activate
	// whatever unrelated element still happens to have focus.
	UIElement* currentFocus = m_focusNavigator->GetCurrentFocus();
	if (currentFocus && !pointerJustReleased)
	{
		bool accept = input.IsInputJustReleased("UIAccept");
		if (accept)
		{
			currentFocus->OnActivate(context);
		}
		// if (keyboard.lastKeyPressed != 0)
		//{
		//     currentFocus->OnKeyPressed(keyboard.lastKeyPressed);
		// }
	}
}

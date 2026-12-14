#include "WrenUI.h"

#include "Engine/UI/InputGlyphs.h"
#include "Engine/UI/UIManager.h"

#ifdef DEBUG
	#include <Trace/wren_trace.h>
#endif
#include "Engine/GameContext.h"
#include "Engine/Renderer/UIRenderer.h"
#include "Engine/Scripting/WrenBindingRegistry.h"
#include "Engine/Scripting/WrenCallback.h"
#include "Engine/UI/UIBackdrop.h"
#include "Engine/UI/UIBorder.h"
#include "Engine/UI/UIClip.h"
#include "Engine/UI/UIColor.h"
#include "Engine/UI/UIGradient.h"
#include "Engine/UI/UIInputHint.h"
#include "Engine/UI/UILabel.h"
#include "Engine/UI/UINineSlice.h"
#include "Engine/UI/UIPanel.h"
#include "Engine/UI/UIRichLabel.h"
#include "Engine/UI/UIScroll.h"
#include "Engine/UI/UIShadow.h"
#include "Engine/UI/UITexture.h"
#include "WrenMath.h"
#include "WrenResourceManager.h"

// ============================================================================
// UI MANAGER BINDINGS
// ============================================================================

// UIManager.addUIElement(UIElenent)
void wren_UIManagerAddUIElement(WrenVM* vm)
{
	Struktur::GameContext* context     = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	Struktur::UI::UIManager& uiManager = context->GetUIManager();

	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));

	uiManager.AddElement(std::unique_ptr<Struktur::UI::UIElement>(uiElement->element));
	uiElement->ownedByWren = false;

	// First batch-assignment pass for this tree. Marking the root as a batch root (rather than just handing
	// AssignBatches a batch created here) means AssignBatches creates and records it as m_ownBatch itself - which
	// is what makes UIElement::Dispose() actually destroy it later. Without this, removing the tree via
	// UIManager.removeUIElement would leak its GPU buffers and, worse, leave the batch active in UIRenderer's
	// m_batches, still being drawn by Flush() forever with whatever it last held.
	uiElement->element->SetBatchRoot(true);
	context->GetUIRenderer().AssignBatches(uiElement->element, Struktur::Renderer::UIBatchHandle{});
}

// UIManager.removeUIElement(UIElenent)
void wren_UIManagerRemoveUIElement(WrenVM* vm)
{
	Struktur::GameContext* context     = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	Struktur::UI::UIManager& uiManager = context->GetUIManager();

	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));

	ASSERT_MSG(!uiElement->ownedByWren, "UIElement is registered with the UI Manager.");
	uiManager.RemoveElement(*context, uiElement->element);

	uiElement->element = nullptr;
}

// UIManager.setFocus(UIElenent)
void wren_UIManagerSetFocus(WrenVM* vm)
{
	Struktur::GameContext* context     = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	Struktur::UI::UIManager& uiManager = context->GetUIManager();

	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));

	if (!uiElement->element->IsFocusable())
	{
		BREAK_MSG("UIElement is not focusable can't be focused");
		return;
	}
	uiManager.SetFocus(uiElement->element);
}

// UIManager.clearFocusElements()
// Drops the current focus. Deferred like setFocus: UIManager::SetFocus only records the change, and
// UIManager::Update applies it after input handling - which is where the old element's OnLoseFocus (often a Wren
// callback) runs. Calling FocusNavigator::Clear here instead would invoke that callback re-entrantly from inside
// this foreign method (wrenCall while Wren is already running asserts), and would also wipe the navigator's
// registry of still-alive focusable elements - that's UIManager::Clear's job, right before it disposes them all.
void wren_UIManagerClearFocusElements(WrenVM* vm)
{
	Struktur::GameContext* context     = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	Struktur::UI::UIManager& uiManager = context->GetUIManager();
	uiManager.SetFocus(nullptr);
}

// ============================================================================
// UI Element - Foreign class wrapping UILabel
// ============================================================================

// Allocator - this is a virtual class but still needs one so create an empty ui element
void wren_UIElementAllocate(WrenVM* vm)
{
	// Allocate foreign object
	WrenUIElement* uiElement = (WrenUIElement*)wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

// Finalizer - called when garbage collected
void wren_UIElementFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIElement.setVisible(isVisible)
void wren_UIElementSetVisible(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setVisible: element is Null");
		return;
	}
	bool isVisible = wrenGetSlotBool(vm, 1);
	uiElement->element->SetVisible(isVisible);
}

// UIElement.getVisible(isVisible)
void wren_UIElementGetVisible(WrenVM* vm)
{
	WrenUIElement* uiElement = (WrenUIElement*)wrenGetSlotForeign(vm, 0);
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getVisible: element is Null");
		return;
	}
	wrenSetSlotBool(vm, 0, uiElement->element->IsVisible());
}

// UIElement.setEnabled(isEnabled)
void wren_UIElementSetEnabled(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setVisible: element is Null");
		return;
	}
	bool isEnabled = wrenGetSlotBool(vm, 1);
	uiElement->element->SetEnabled(isEnabled);
}

// UIElement.getEnabled()
void wren_UIElementGetEnabled(WrenVM* vm)
{
	WrenUIElement* uiElement = (WrenUIElement*)wrenGetSlotForeign(vm, 0);
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getVisible: element is Null");
		return;
	}
	wrenSetSlotBool(vm, 0, uiElement->element->IsEnabled());
}

// UIElement.setFocusable(isFocusable)
void wren_UIElementSetFocusable(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setVisible: element is Null");
		return;
	}
	bool isFocusable = wrenGetSlotBool(vm, 1);
	// SetFocusable now registers/unregisters with the owning UIManager's FocusNavigator itself (see
	// UIElement::SetFocusable) - no follow-up call needed here any more.
	uiElement->element->SetFocusable(isFocusable);
}

// UIElement.getFocusable()
void wren_UIElementGetFocusable(WrenVM* vm)
{
	WrenUIElement* uiElement = (WrenUIElement*)wrenGetSlotForeign(vm, 0);
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getVisible: element is Null");
		return;
	}
	wrenSetSlotBool(vm, 0, uiElement->element->IsFocusable());
}

// UIElement.setPosition(positionPixel, positionPercentage)
void wren_UIElementSetPosition(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: label is Null");
		return;
	}
	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	uiElement->element->SetPosition(positionPixel->value, positionPercentage->value);
}

// UIElement.getPosition()
void wren_UIElementGetPosition(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}
	wrenEnsureSlots(vm, 2);  // zero-arg getter: only slot 0 exists until we ask for slot 1
	wrenGetVariable(vm, "math", "Vec2", 1);  // Get class into slot 1
	WrenVec2* vec2 = (WrenVec2*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenVec2));
	new (vec2) WrenVec2(uiElement->element->GetPosition());
}

// UIElement.setAnchorPoint(anchorPoint)
void wren_UIElementSetAnchorPoint(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setAnchorPoint: label is Null");
		return;
	}
	WrenVec2* anchorPoint = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	uiElement->element->SetAnchorPoint(anchorPoint->value);
}

// UIElement.setSize(sizePixel, sizePercentage)
void wren_UIElementSetSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setSize: uiElement is Null");
		return;
	}
	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	uiElement->element->SetSize(positionPixel->value, positionPercentage->value);
}

// UIElement.getSize()
void wren_UIElementGetSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}
	wrenEnsureSlots(vm, 2);  // zero-arg getter: only slot 0 exists until we ask for slot 1
	wrenGetVariable(vm, "math", "Vec2", 1);  // Get class into slot 1
	WrenVec2* vec2 = (WrenVec2*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenVec2));
	new (vec2) WrenVec2(uiElement->element->GetSize());
}

// UIElement.getBounds()
void wren_UIElementGetBounds(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.getBounds: uiElement is Null");
		return;
	}
	wrenEnsureSlots(vm, 2);  // zero-arg getter: only slot 0 exists until we ask for slot 1
	wrenGetVariable(vm, "math", "Vec2", 1);  // Get class into slot 1
	WrenRect* rect = (WrenRect*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenRect));
	new (rect) WrenRect(uiElement->element->GetBounds());
}

// UIElement.setTabIndex(tabIndex)
void wren_UIElementSetTabIndex(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTabIndex: element is Null");
		return;
	}
	int tabIndex = static_cast<int>(wrenGetSlotDouble(vm, 1));
	uiElement->element->SetTabIndex(tabIndex);
}

// UIElement.getTabIndex()
void wren_UIElementGetTabIndex(WrenVM* vm)
{
	WrenUIElement* uiElement = (WrenUIElement*)wrenGetSlotForeign(vm, 0);
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getTabIndex: element is Null");
		return;
	}
	wrenSetSlotDouble(vm, 0, uiElement->element->GetTabIndex());
}

// UIElement.setNavigationNeighbor(dir, neighborElement)
void wren_UIElementSetNavigationNeighbor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setNavigationNeighbor: element is Null");
		return;
	}
	Struktur::UI::NavigationDirection dir = static_cast<Struktur::UI::NavigationDirection>(wrenGetSlotDouble(vm, 1));
	WrenUIElement* neighborElement        = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 2));
	uiElement->element->SetNavigationNeighbor(dir, neighborElement->element);
}

// UIElement.GetNavigationNeighbor(dir)
void wren_UIElementGetNavigationNeighbor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.GetNavigationNeighbor: element is Null");
		return;
	}
	Struktur::UI::NavigationDirection dir = static_cast<Struktur::UI::NavigationDirection>(wrenGetSlotDouble(vm, 1));
	wrenGetVariable(vm, "ui", "UIElement", 1);  // Get class into slot 1
	WrenUIElement* neighborElement = (WrenUIElement*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenUIElement));
	new (neighborElement) WrenUIElement{uiElement->element->GetNavigationNeighbor(dir)};
}

// UIElement.getParent()
void wren_UIElementGetParent(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getParent: element is Null");
		return;
	}
	wrenGetVariable(vm, "ui", "UIElement", 1);  // Get class into slot 1
	WrenUIElement* parentElement = (WrenUIElement*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenUIElement));
	new (parentElement) WrenUIElement{uiElement->element->GetParent()};
}

// UIElement.getChildren()
void wren_UIElementGetChildren(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getChildren: element is Null");
		return;
	}
	// TODO return a list of elements
	// wrenGetVariable(vm, "ui", "UIElement", 1);  // Get class into slot 1
	// WrenUIElement* parentElement = (WrenUIElement*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenUIElement));
	// new (parentElement) WrenUIElement{uiElement->element->GetChildren()[0]};
}

// UIElement.setZIndex(zIndex)
void wren_UIElementSetZIndex(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setZIndex: element is Null");
		return;
	}
	int zIndex = static_cast<int>(wrenGetSlotDouble(vm, 1));
	uiElement->element->SetZIndex(zIndex);

	// SetZIndex alone only reorders quads within a shared batch (see UIElement::SetZIndex's own comment) - a
	// batch root's cross-batch order (UIBatch::drawOrder) needs this explicit follow-up, the same "renderer-side
	// state needs its own sync call" contract SetBatchRoot's comment already documents for AssignBatches. Only
	// meaningful once a real batch actually exists (GetBatch().IsValid()) - a batch root set up before its first
	// AssignBatches pass (e.g. UIClip/UIScroll, which call SetBatchRoot(true) in their own constructor rather
	// than only once attached via UIManager.addUIElement) has no batch yet to redirect; AssignBatches' own
	// "Initial sync only" step already seeds drawOrder from GetZIndex() once that first pass actually runs.
	if (uiElement->element->IsBatchRoot() && uiElement->element->GetBatch().IsValid())
	{
		Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
		context->GetUIRenderer().SetBatchDrawOrder(uiElement->element->GetBatch(), zIndex);
	}
}

// UIElement.getZIndex()
void wren_UIElementGetZIndex(WrenVM* vm)
{
	WrenUIElement* uiElement = (WrenUIElement*)wrenGetSlotForeign(vm, 0);
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.getZIndex: element is Null");
		return;
	}
	wrenSetSlotDouble(vm, 0, uiElement->element->GetZIndex());
}

// UIElement.addChild(child)
// UIElement.setBatchRoot(isRoot) - opts this element (and every descendant that isn't a batch root itself) into its
// own UI batch, so changing anything in it redraws only that batch: e.g. an animating overlay nested inside a big
// mostly-static panel. Its draw order among the other batches is its z-index. Top-level elements (UIManager.
// addUIElement) always have their own batch already - see UIRenderer::SetBatchRoot.
void wren_UIElementSetBatchRoot(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setBatchRoot: element is Null");
		return;
	}
	bool isRoot                    = wrenGetSlotBool(vm, 1);
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	context->GetUIRenderer().SetBatchRoot(uiElement->element, isRoot);
}

// UIElement.isBatchRoot() -> bool
void wren_UIElementIsBatchRoot(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	wrenSetSlotBool(vm, 0, uiElement->element != nullptr && uiElement->element->IsBatchRoot());
}

void wren_UIElementAddChild(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}
	WrenUIElement* child = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));
	uiElement->element->AddChild(child->element);
	child->ownedByWren = false;

	// Re-run assignment for the whole tree (not just uiElement->element) - assignment always walks from the
	// root (see UIRenderer::AssignBatches), and the new child can shift which batch it and its own subtree
	// should share. Reuses the root's already-assigned ambient batch (set by UIManager.addUIElement's initial
	// pass, or an earlier one of these calls) if it has one, rather than minting a new one every time.
	Struktur::GameContext* context                 = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	Struktur::UI::UIElement* root                  = uiElement->element->GetRoot();
	Struktur::Renderer::UIBatchHandle ambientBatch = root->GetBatch();
	if (!ambientBatch.IsValid())
	{
		ambientBatch = context->GetUIRenderer().CreateBatch();
	}
	context->GetUIRenderer().AssignBatches(root, ambientBatch);
}

// UIElement.removeChild(child) -> bool
void wren_UIElementRemoveChild(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}
	WrenUIElement* child = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));

	// RemoveChild now needs a context (it Dispose()s the removed subtree before destroying it - see
	// UIElement::RemoveChild's own comment), so fetch it before the call rather than only in the success branch
	// below.
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	bool success                   = uiElement->element->RemoveChild(*context, child->element);
	wrenSetSlotBool(vm, 0, success);

	if (success)
	{
		// child->element now points at a destroyed object (RemoveChild erases it immediately) - null it so any
		// further access from Wren hits this file's usual "element is Null" guard instead of dereferencing freed
		// memory, matching wren_UIManagerRemoveUIElement's own pattern for the equivalent case.
		child->element = nullptr;

		// Same re-assignment as addChild above.
		Struktur::UI::UIElement* root                  = uiElement->element->GetRoot();
		Struktur::Renderer::UIBatchHandle ambientBatch = root->GetBatch();
		if (!ambientBatch.IsValid())
		{
			ambientBatch = context->GetUIRenderer().CreateBatch();
		}
		context->GetUIRenderer().AssignBatches(root, ambientBatch);
	}
}

// UIElement.setOnClick { |sender, mousePos| ... }
void wren_UIElementSetOnClick(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnClick(
	    Struktur::UI::UIClickCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// UIElement.setOnFocus { |sender| ... }
void wren_UIElementSetOnFocus(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnFocus(
	    Struktur::UI::UIFocusCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// UIElement.setOnLoseFocus { |sender| ... }
void wren_UIElementSetOnLoseFocus(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnLoseFocus(
	    Struktur::UI::UIFocusCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// UIElement.setOnHover { |sender, mousePos| ... }
void wren_UIElementSetOnHover(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnHover(
	    Struktur::UI::UIHoverCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// UIElement.setOnKeyPressed { |sender, key| ... }
void wren_UIElementSetOnKeyPressed(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnKeyPressed(
	    Struktur::UI::UIKeyCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// UIElement.setOnActivate { |sender| ... }
void wren_UIElementSetOnActivate(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setPosition: uiElement is Null");
		return;
	}

	WrenHandle* callback = wrenGetSlotHandle(vm, 1);

	uiElement->element->SetOnActivate(
	    Struktur::UI::UIActivateCallback(std::make_unique<Struktur::Callback::WrenCallback>(callback)));
}

// ============================================================================
// UILABEL BINDINGS
// ============================================================================

// Allocator - this is a virtual class but still needs one so create an empty ui element
void wren_UILabelAllocate(WrenVM* vm)
{
	// Allocate foreign object
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

// Finalizer - called when garbage collected
void wren_UILabelFinalize(void* data)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(data);
	uiElement->~WrenUIElement();
}

// UILabel.new(_,_,_)
void wren_UILabelNew(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	WrenUIElement* uiElement       = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	// Initialise with constructor parameters if provided
	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	const char* labelText        = wrenGetSlotString(vm, 3);
	if (wrenGetSlotCount(vm) >= 5)
	{
		float fontSize = static_cast<float>(wrenGetSlotDouble(vm, 4));
		auto* label =
		    new Struktur::UI::UILabel(*context, positionPixel->value, positionPercentage->value, labelText, fontSize);
		new (uiElement) WrenUIElement{label};
	}
	else
	{
		auto* label = new Struktur::UI::UILabel(*context, positionPixel->value, positionPercentage->value, labelText);
		new (uiElement) WrenUIElement{label};
	}
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UILabel.setFont(font)
void wren_UILabelSetFont(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UILabel.setFont: label is Null");
		return;
	}
	WrenFontHandle* font         = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetFont(font->resource);
}

// UILabel.setTextColor(color)
void wren_UILabelSetTextColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextColor: label is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetTextColor(rayColor);
}

// UILabel.setAlignment(textAlignment)
void wren_UILabelSetAlignment(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextAlignment: label is Null");
		return;
	}
	Struktur::UI::TextAlignment textAlignment = static_cast<Struktur::UI::TextAlignment>(wrenGetSlotDouble(vm, 1));
	Struktur::UI::UILabel* label              = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetAlignment(textAlignment);
}

// UILabel.setFontSize(size)
void wren_UILabelSetFontSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextAlignment: label is Null");
		return;
	}
	float size                   = static_cast<float>(wrenGetSlotDouble(vm, 1));
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetFontSize(size);
}

// UILabel.setWordWrap(wordWrap)
void wren_UILabelSetWordWrap(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextAlignment: label is Null");
		return;
	}
	Struktur::UI::TextWrapping textWrapping = static_cast<Struktur::UI::TextWrapping>(wrenGetSlotDouble(vm, 1));
	Struktur::UI::UILabel* label            = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetWordWrap(textWrapping);
}

// UILabel.setText(newText)
void wren_UILabelSetText(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextAlignment: label is Null");
		return;
	}
	const char* newText          = wrenGetSlotString(vm, 1);
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetText(newText);
}

// UILabel.getText()
void wren_UILabelGetText(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setTextAlignment: label is Null");
		return;
	}
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	wrenSetSlotString(vm, 1, label->GetText().c_str());
}

// UILabel.setBoundingBoxToText()
void wren_UILabelSetBoundingBoxToText(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIElement.setBoundingBoxToText: label is Null");
		return;
	}
	Struktur::UI::UILabel* label = dynamic_cast<Struktur::UI::UILabel*>(uiElement->element);
	label->SetBoundingBoxToText();
}

// ============================================================================
// UIPANEL BINDINGS
// ============================================================================

// Allocator - this is a virtual class but still needs one so create an empty ui element
void wren_UIPanelAllocate(WrenVM* vm)
{
	// Allocate foreign object
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

// Finalizer - called when garbage collected
void wren_UIPanelFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIPanel.new(_,_,_)
void wren_UIPanelNew(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	WrenUIElement* uiElement       = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	// Initialise with constructor parameters if provided
	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* panel = new Struktur::UI::UIPanel(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                        sizePercentage->value);
	new (uiElement) WrenUIElement{panel};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIPanel.setBackgroundTexture(texture)
void wren_UIPanelSetBackgroundTexture(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIPanel.SetBackgroundTexture: panel is Null");
		return;
	}
	WrenTextureHandle* texture   = (WrenTextureHandle*)wrenGetSlotForeign(vm, 1);
	Struktur::UI::UIPanel* panel = dynamic_cast<Struktur::UI::UIPanel*>(uiElement->element);
	panel->SetBackgroundTexture(texture->resource);
}

// UIPanel.clearBackgroundTexture(texture)
void wren_UIPanelClearBackgroundTexture(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIPanel.SetBackgroundTexture: panel is Null");
		return;
	}
	Struktur::UI::UIPanel* panel = dynamic_cast<Struktur::UI::UIPanel*>(uiElement->element);
	panel->ClearBackgroundTexture();
}

// UIPanel.setBackgroundColor(color)
void wren_UIPanelSetBackgroundColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIPanel.setBackgroundColor: panel is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UIPanel* panel = dynamic_cast<Struktur::UI::UIPanel*>(uiElement->element);
	panel->SetBackgroundColor(rayColor);
}

// UIPanel.setBorderColor(color)
void wren_UIPanelSetBorderColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIPanel.setBorderColor: panel is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UIPanel* panel = dynamic_cast<Struktur::UI::UIPanel*>(uiElement->element);
	panel->SetBorderColor(rayColor);
}

// UIPanel.setBorderWidth(width)
void wren_UIPanelSetBorderWidth(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIPanel.setBorderWidth: panel is Null");
		return;
	}
	float width                   = (float)wrenGetSlotDouble(vm, 1);
	Struktur::UI::UIPanel* panel = dynamic_cast<Struktur::UI::UIPanel*>(uiElement->element);
	panel->SetBorderWidth(width);
}

// ============================================================================
// UICOLOR BINDINGS
// ============================================================================

void wren_UIColorAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIColorFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIColor.new(_,_,_,_)
void wren_UIColorNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* color = new Struktur::UI::UIColor(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                        sizePercentage->value);
	new (uiElement) WrenUIElement{color};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIColor.setColor(color)
void wren_UIColorSetColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIColor.setColor: element is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UIColor* uiColor = dynamic_cast<Struktur::UI::UIColor*>(uiElement->element);
	uiColor->SetColor(rayColor);
}

// ============================================================================
// UIGRADIENT BINDINGS
// ============================================================================

void wren_UIGradientAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIGradientFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIGradient.new(_,_,_,_)
void wren_UIGradientNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* gradient = new Struktur::UI::UIGradient(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                              sizePercentage->value);
	new (uiElement) WrenUIElement{gradient};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIGradient.setStops(positions, colors) - a list of numbers 0..1 and a list of Vec4 colours of the same length.
void wren_UIGradientSetStops(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIGradient.setStops: element is Null");
		return;
	}
	if (wrenGetSlotType(vm, 1) != WREN_TYPE_LIST || wrenGetSlotType(vm, 2) != WREN_TYPE_LIST)
	{
		DEBUG_ERROR("UIGradient.setStops: expected a list of positions and a list of colours");
		return;
	}
	const int count = wrenGetListCount(vm, 1);
	if (wrenGetListCount(vm, 2) != count)
	{
		DEBUG_ERROR("UIGradient.setStops: %d positions but %d colours", count, wrenGetListCount(vm, 2));
		return;
	}

	wrenEnsureSlots(vm, 4);  // slot 3 holds one list element at a time
	std::vector<Struktur::UI::GradientStop> stops;
	stops.reserve(count);
	for (int i = 0; i < count; ++i)
	{
		wrenGetListElement(vm, 1, i, 3);
		if (wrenGetSlotType(vm, 3) != WREN_TYPE_NUM)
		{
			DEBUG_ERROR("UIGradient.setStops: position %d is not a number", i);
			return;
		}
		const float position = static_cast<float>(wrenGetSlotDouble(vm, 3));
		wrenGetListElement(vm, 2, i, 3);
		if (wrenGetSlotType(vm, 3) != WREN_TYPE_FOREIGN)
		{
			DEBUG_ERROR("UIGradient.setStops: colour %d is not a Vec4", i);
			return;
		}
		const WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 3));
		stops.push_back({position, Struktur::Util::Color{(unsigned char)color->value.r, (unsigned char)color->value.g,
		                                                 (unsigned char)color->value.b,
		                                                 (unsigned char)color->value.a}});
	}
	static_cast<Struktur::UI::UIGradient*>(uiElement->element)->SetStops(std::move(stops));
}

// UIGradient.setVertical(isVertical)
void wren_UIGradientSetVertical(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIGradient.setVertical: element is Null");
		return;
	}
	static_cast<Struktur::UI::UIGradient*>(uiElement->element)->SetVertical(wrenGetSlotBool(vm, 1));
}

// UIGradient.setRepeat(length)
void wren_UIGradientSetRepeat(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIGradient.setRepeat: element is Null");
		return;
	}
	const float length = static_cast<float>(wrenGetSlotDouble(vm, 1));
	static_cast<Struktur::UI::UIGradient*>(uiElement->element)->SetRepeat(length);
}

// UIGradient.setScroll(speed, offset)
void wren_UIGradientSetScroll(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIGradient.setScroll: element is Null");
		return;
	}
	const float speed  = static_cast<float>(wrenGetSlotDouble(vm, 1));
	const float offset = static_cast<float>(wrenGetSlotDouble(vm, 2));
	static_cast<Struktur::UI::UIGradient*>(uiElement->element)->SetScroll(speed, offset);
}

// ============================================================================
// UISHADOW BINDINGS
// ============================================================================

void wren_UIShadowAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIShadowFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIShadow.new(_,_,_,_)
void wren_UIShadowNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* shadow = new Struktur::UI::UIShadow(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                          sizePercentage->value);
	new (uiElement) WrenUIElement{shadow};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIShadow.setColor(color) - a Vec4 of 0..255 channels.
void wren_UIShadowSetColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIShadow.setColor: element is Null");
		return;
	}
	const WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	static_cast<Struktur::UI::UIShadow*>(uiElement->element)->SetColor(Struktur::Util::Color(color->value));
}

// UIShadow.setShape(cornerRadius, sigma)
void wren_UIShadowSetShape(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIShadow.setShape: element is Null");
		return;
	}
	const float cornerRadius = static_cast<float>(wrenGetSlotDouble(vm, 1));
	const float sigma        = static_cast<float>(wrenGetSlotDouble(vm, 2));
	static_cast<Struktur::UI::UIShadow*>(uiElement->element)->SetShape(cornerRadius, sigma);
}

// ============================================================================
// UIBACKDROP BINDINGS
// ============================================================================

void wren_UIBackdropAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIBackdropFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIBackdrop.new(_,_,_,_)
void wren_UIBackdropNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* backdrop = new Struktur::UI::UIBackdrop(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                              sizePercentage->value);
	new (uiElement) WrenUIElement{backdrop};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIBackdrop.setCornerRadius(radius)
void wren_UIBackdropSetCornerRadius(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBackdrop.setCornerRadius: element is Null");
		return;
	}
	const float radius = static_cast<float>(wrenGetSlotDouble(vm, 1));
	static_cast<Struktur::UI::UIBackdrop*>(uiElement->element)->SetCornerRadius(radius);
}

// UIBackdrop.setLens(fringe, bend, calmRadius)
void wren_UIBackdropSetLens(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBackdrop.setLens: element is Null");
		return;
	}
	Struktur::Renderer::BackdropLens lens;
	lens.fringe     = static_cast<float>(wrenGetSlotDouble(vm, 1));
	lens.bend       = static_cast<float>(wrenGetSlotDouble(vm, 2));
	lens.calmRadius = static_cast<float>(wrenGetSlotDouble(vm, 3));
	Struktur::UI::UIBackdrop* backdrop = static_cast<Struktur::UI::UIBackdrop*>(uiElement->element);
	lens.sharp                         = backdrop->GetLens().sharp;
	backdrop->SetLens(lens);
}

// UIBackdrop.setSharp(sharp)
void wren_UIBackdropSetSharp(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBackdrop.setSharp: element is Null");
		return;
	}
	Struktur::UI::UIBackdrop* backdrop = static_cast<Struktur::UI::UIBackdrop*>(uiElement->element);
	Struktur::Renderer::BackdropLens lens = backdrop->GetLens();
	lens.sharp                            = wrenGetSlotBool(vm, 1);
	backdrop->SetLens(lens);
}

// UIBackdrop.setFadeIn(seconds)
void wren_UIBackdropSetFadeIn(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBackdrop.setFadeIn: element is Null");
		return;
	}
	const float seconds = static_cast<float>(wrenGetSlotDouble(vm, 1));
	static_cast<Struktur::UI::UIBackdrop*>(uiElement->element)->SetFadeIn(seconds);
}

// UIBackdrop.setLook(sigma, innerTint, outerTint) - static, shared by every backdrop.
void wren_UIBackdropSetLook(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	const float sigma              = static_cast<float>(wrenGetSlotDouble(vm, 1));
	const WrenVec4* innerTint      = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 2));
	const WrenVec4* outerTint      = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 3));
	context->GetUIRenderer().SetBackdropLook(sigma, Struktur::Util::Color(innerTint->value),
	                                         Struktur::Util::Color(outerTint->value));
}

// ============================================================================
// UITEXTURE BINDINGS
// ============================================================================

void wren_UITextureAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UITextureFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UITexture.new(_,_,_,_)
void wren_UITextureNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* texture = new Struktur::UI::UITexture(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                            sizePercentage->value);
	new (uiElement) WrenUIElement{texture};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UITexture.setTexture(texture)
void wren_UITextureSetTexture(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UITexture.setTexture: element is Null");
		return;
	}
	WrenTextureHandle* texture         = (WrenTextureHandle*)wrenGetSlotForeign(vm, 1);
	Struktur::UI::UITexture* uiTexture = dynamic_cast<Struktur::UI::UITexture*>(uiElement->element);
	uiTexture->SetTexture(texture->resource);
}

// UITexture.setTint(color)
void wren_UITextureSetTint(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UITexture.setTint: element is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UITexture* uiTexture = dynamic_cast<Struktur::UI::UITexture*>(uiElement->element);
	uiTexture->SetTint(rayColor);
}

// UITexture.setSourceRect(x, y, width, height)
void wren_UITextureSetSourceRect(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UITexture.setSourceRect: element is Null");
		return;
	}
	float x                            = (float)wrenGetSlotDouble(vm, 1);
	float y                            = (float)wrenGetSlotDouble(vm, 2);
	float width                        = (float)wrenGetSlotDouble(vm, 3);
	float height                       = (float)wrenGetSlotDouble(vm, 4);
	Struktur::UI::UITexture* uiTexture = dynamic_cast<Struktur::UI::UITexture*>(uiElement->element);
	uiTexture->SetSourceRect(Struktur::Util::Math::Rect{x, y, width, height});
}

// UITexture.clearSourceRect()
void wren_UITextureClearSourceRect(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UITexture.clearSourceRect: element is Null");
		return;
	}
	Struktur::UI::UITexture* uiTexture = dynamic_cast<Struktur::UI::UITexture*>(uiElement->element);
	uiTexture->ClearSourceRect();
}

// ============================================================================
// UIInputHint - a button prompt for an action (see UIInputHint.h)
// ============================================================================

void wren_UIInputHintAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIInputHintFinalize(void* data)
{
	static_cast<WrenUIElement*>(data)->~WrenUIElement();
}

// UIInputHint.new(absolutePosition, relativePosition, action)
void wren_UIInputHintNew(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	WrenUIElement* uiElement       = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	WrenVec2* positionPixel        = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage   = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	const char* action             = wrenGetSlotString(vm, 3);
	auto* hint = new Struktur::UI::UIInputHint(*context, positionPixel->value, positionPercentage->value, action);
	new (uiElement) WrenUIElement{hint};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// Resolves slot 0 to the hint, logging and returning nullptr if it's gone or isn't a UIInputHint.
static Struktur::UI::UIInputHint* GetInputHint(WrenVM* vm, const char* method)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	auto* hint = uiElement->element ? dynamic_cast<Struktur::UI::UIInputHint*>(uiElement->element) : nullptr;
	if (!hint)
	{
		DEBUG_ERROR("UIInputHint.%s: element is Null", method);
	}
	return hint;
}

// UIInputHint.setAction(action)
void wren_UIInputHintSetAction(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setAction"))
	{
		hint->SetAction(*context, wrenGetSlotString(vm, 1));
	}
}

// UIInputHint.setLabel(text)
void wren_UIInputHintSetLabel(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setLabel"))
	{
		hint->SetLabel(*context, wrenGetSlotString(vm, 1));
	}
}

// UIInputHint.setFont(font)
void wren_UIInputHintSetFont(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setFont"))
	{
		WrenFontHandle* font = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
		hint->SetFont(*context, font->resource);
	}
}

// UIInputHint.setFontSize(size)
void wren_UIInputHintSetFontSize(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setFontSize"))
	{
		hint->SetFontSize(*context, (float)wrenGetSlotDouble(vm, 1));
	}
}

// UIInputHint.setGlyphScale(scale)
void wren_UIInputHintSetGlyphScale(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setGlyphScale"))
	{
		hint->SetGlyphScale(*context, (int)wrenGetSlotDouble(vm, 1));
	}
}

// UIInputHint.setSpacing(glyphGap, labelGap)
void wren_UIInputHintSetSpacing(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	if (auto* hint = GetInputHint(vm, "setSpacing"))
	{
		hint->SetSpacing(*context, (float)wrenGetSlotDouble(vm, 1), (float)wrenGetSlotDouble(vm, 2));
	}
}

// UIInputHint.setTextColor(color)
void wren_UIInputHintSetTextColor(WrenVM* vm)
{
	if (auto* hint = GetInputHint(vm, "setTextColor"))
	{
		WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
		hint->SetTextColor(Struktur::Util::Color{(unsigned char)color->value.r, (unsigned char)color->value.g,
		                                         (unsigned char)color->value.b, (unsigned char)color->value.a});
	}
}

// InputGlyphs.load(path) - the button-art map hints resolve against (see UI::InputGlyphs).
void wren_InputGlyphsLoad(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	wrenSetSlotBool(vm, 0, context->GetInputGlyphs().Load(*context, wrenGetSlotString(vm, 1)));
}

// ============================================================================
// UININESLICE BINDINGS
// ============================================================================

void wren_UINineSliceAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UINineSliceFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UINineSlice.new(_,_,_,_)
void wren_UINineSliceNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* nineSlice = new Struktur::UI::UINineSlice(positionPixel->value, positionPercentage->value,
	                                                sizePixel->value, sizePercentage->value);
	new (uiElement) WrenUIElement{nineSlice};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UINineSlice.setTexture(texture)
void wren_UINineSliceSetTexture(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UINineSlice.setTexture: element is Null");
		return;
	}
	WrenTextureHandle* texture           = (WrenTextureHandle*)wrenGetSlotForeign(vm, 1);
	Struktur::UI::UINineSlice* nineSlice = dynamic_cast<Struktur::UI::UINineSlice*>(uiElement->element);
	nineSlice->SetTexture(texture->resource);
}

// UINineSlice.setTint(color)
void wren_UINineSliceSetTint(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UINineSlice.setTint: element is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UINineSlice* nineSlice = dynamic_cast<Struktur::UI::UINineSlice*>(uiElement->element);
	nineSlice->SetTint(rayColor);
}

// UINineSlice.setBorder(left, right, top, bottom)
void wren_UINineSliceSetBorder(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UINineSlice.setBorder: element is Null");
		return;
	}
	float left                           = (float)wrenGetSlotDouble(vm, 1);
	float right                          = (float)wrenGetSlotDouble(vm, 2);
	float top                            = (float)wrenGetSlotDouble(vm, 3);
	float bottom                         = (float)wrenGetSlotDouble(vm, 4);
	Struktur::UI::UINineSlice* nineSlice = dynamic_cast<Struktur::UI::UINineSlice*>(uiElement->element);
	nineSlice->SetBorder(left, right, top, bottom);
}

// UINineSlice.setScale(scale)
void wren_UINineSliceSetScale(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UINineSlice.setScale: element is Null");
		return;
	}
	float scale                          = (float)wrenGetSlotDouble(vm, 1);
	Struktur::UI::UINineSlice* nineSlice = dynamic_cast<Struktur::UI::UINineSlice*>(uiElement->element);
	nineSlice->SetScale(scale);
}

// ============================================================================
// UIBORDER BINDINGS
// ============================================================================

void wren_UIBorderAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIBorderFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIBorder.new(_,_,_,_)
void wren_UIBorderNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* border = new Struktur::UI::UIBorder(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                          sizePercentage->value);
	new (uiElement) WrenUIElement{border};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIBorder.setColor(color)
void wren_UIBorderSetColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBorder.setColor: element is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UIBorder* uiBorder = dynamic_cast<Struktur::UI::UIBorder*>(uiElement->element);
	uiBorder->SetColor(rayColor);
}

// UIBorder.setWidth(width)
void wren_UIBorderSetWidth(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIBorder.setWidth: element is Null");
		return;
	}
	float width                     = (float)wrenGetSlotDouble(vm, 1);
	Struktur::UI::UIBorder* uiBorder = dynamic_cast<Struktur::UI::UIBorder*>(uiElement->element);
	uiBorder->SetWidth(width);
}

// ============================================================================
// UICLIP BINDINGS
// ============================================================================

void wren_UIClipAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIClipFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIClip.new(_,_,_,_)
void wren_UIClipNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* clip = new Struktur::UI::UIClip(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                      sizePercentage->value);
	new (uiElement) WrenUIElement{clip};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// ============================================================================
// UISCROLL BINDINGS
// ============================================================================

void wren_UIScrollAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIScrollFinalize(void* data)
{
	WrenUIElement* uiElement = (WrenUIElement*)data;
	uiElement->~WrenUIElement();
}

// UIScroll.new(_,_,_,_)
void wren_UIScrollNew(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));

	WrenVec2* positionPixel      = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	WrenVec2* sizePixel          = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 3));
	WrenVec2* sizePercentage     = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 4));
	auto* scroll = new Struktur::UI::UIScroll(positionPixel->value, positionPercentage->value, sizePixel->value,
	                                          sizePercentage->value);
	new (uiElement) WrenUIElement{scroll};
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIScroll.setVerticalScrollEnabled(enabled)
void wren_UIScrollSetVerticalScrollEnabled(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setVerticalScrollEnabled: element is Null");
		return;
	}
	bool enabled                    = wrenGetSlotBool(vm, 1);
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetVerticalScrollEnabled(enabled);
}

// UIScroll.setHorizontalScrollEnabled(enabled)
void wren_UIScrollSetHorizontalScrollEnabled(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setHorizontalScrollEnabled: element is Null");
		return;
	}
	bool enabled                    = wrenGetSlotBool(vm, 1);
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetHorizontalScrollEnabled(enabled);
}

// UIScroll.setScrollOffset(offset)
void wren_UIScrollSetScrollOffset(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setScrollOffset: element is Null");
		return;
	}
	WrenVec2* offset                = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetScrollOffset(offset->value);
}

// UIScroll.getScrollOffset()
void wren_UIScrollGetScrollOffset(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.getScrollOffset: element is Null");
		return;
	}
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	wrenEnsureSlots(vm, 2);  // zero-arg getter: only slot 0 exists until we ask for slot 1
	wrenGetVariable(vm, "math", "Vec2", 1);  // Get class into slot 1
	WrenVec2* vec2 = (WrenVec2*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenVec2));
	new (vec2) WrenVec2(uiScroll->GetScrollOffset());
}

// UIScroll.getContentSize()
void wren_UIScrollGetContentSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.getContentSize: element is Null");
		return;
	}
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	wrenEnsureSlots(vm, 2);  // zero-arg getter: only slot 0 exists until we ask for slot 1
	wrenGetVariable(vm, "math", "Vec2", 1);  // Get class into slot 1
	WrenVec2* vec2 = (WrenVec2*)wrenSetSlotNewForeign(vm, 0, 1, sizeof(WrenVec2));
	new (vec2) WrenVec2(uiScroll->GetContentSize());
}

// UIScroll.setFocusDeadzone(deadzone)
void wren_UIScrollSetFocusDeadzone(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setFocusDeadzone: element is Null");
		return;
	}
	WrenVec2* deadzone               = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetFocusDeadzone(deadzone->value);
}

// UIScroll.setFocusDamping(damping)
void wren_UIScrollSetFocusDamping(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setFocusDamping: element is Null");
		return;
	}
	WrenVec2* damping                = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetFocusDamping(damping->value);
}

// UIScroll.setScrollIndicator(indicator)
void wren_UIScrollSetScrollIndicator(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIScroll.setScrollIndicator: element is Null");
		return;
	}
	WrenUIElement* indicator         = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIScroll* uiScroll = dynamic_cast<Struktur::UI::UIScroll*>(uiElement->element);
	uiScroll->SetScrollIndicator(indicator->element);
}

// ============================================================================
// ICONATLAS BINDINGS - not a UIElement (see WrenIconAtlasHandle), just a data value UIRichLabel.setIconAtlas
// copies out of.
// ============================================================================

void wren_IconAtlasAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenIconAtlasHandle));
}

void wren_IconAtlasFinalize(void* data)
{
	WrenIconAtlasHandle* handle = static_cast<WrenIconAtlasHandle*>(data);
	handle->~WrenIconAtlasHandle();
}

// IconAtlas.new()
void wren_IconAtlasNew(WrenVM* vm)
{
	WrenIconAtlasHandle* handle = static_cast<WrenIconAtlasHandle*>(wrenGetSlotForeign(vm, 0));
	new (handle) WrenIconAtlasHandle();
}

// IconAtlas.setTexture(texture)
void wren_IconAtlasSetTexture(WrenVM* vm)
{
	WrenIconAtlasHandle* handle = static_cast<WrenIconAtlasHandle*>(wrenGetSlotForeign(vm, 0));
	WrenTextureHandle* texture  = static_cast<WrenTextureHandle*>(wrenGetSlotForeign(vm, 1));
	handle->atlas.SetTexture(texture->resource);
}

// IconAtlas.addIcon(name, x, y, width, height)
void wren_IconAtlasAddIcon(WrenVM* vm)
{
	WrenIconAtlasHandle* handle = static_cast<WrenIconAtlasHandle*>(wrenGetSlotForeign(vm, 0));
	const char* name            = wrenGetSlotString(vm, 1);
	float x                     = (float)wrenGetSlotDouble(vm, 2);
	float y                     = (float)wrenGetSlotDouble(vm, 3);
	float width                 = (float)wrenGetSlotDouble(vm, 4);
	float height                = (float)wrenGetSlotDouble(vm, 5);
	handle->atlas.AddIcon(name, Struktur::Util::Math::Rect{x, y, width, height});
}

// ============================================================================
// UIRICHLABEL BINDINGS
// ============================================================================

void wren_UIRichLabelAllocate(WrenVM* vm)
{
	wrenSetSlotNewForeign(vm, 0, 0, sizeof(WrenUIElement));
}

void wren_UIRichLabelFinalize(void* data)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(data);
	uiElement->~WrenUIElement();
}

// UIRichLabel.new(_,_,_) / new(_,_,_,_)
void wren_UIRichLabelNew(WrenVM* vm)
{
	Struktur::GameContext* context = static_cast<Struktur::GameContext*>(wrenGetUserData(vm));
	WrenUIElement* uiElement       = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	WrenVec2* positionPixel        = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 1));
	WrenVec2* positionPercentage   = static_cast<WrenVec2*>(wrenGetSlotForeign(vm, 2));
	const char* markupText         = wrenGetSlotString(vm, 3);
	if (wrenGetSlotCount(vm) >= 5)
	{
		float fontSize = static_cast<float>(wrenGetSlotDouble(vm, 4));
		auto* richLabel = new Struktur::UI::UIRichLabel(*context, positionPixel->value, positionPercentage->value,
		                                                markupText, fontSize);
		new (uiElement) WrenUIElement{richLabel};
	}
	else
	{
		auto* richLabel =
		    new Struktur::UI::UIRichLabel(*context, positionPixel->value, positionPercentage->value, markupText);
		new (uiElement) WrenUIElement{richLabel};
	}
#ifdef DEBUG
	char stackBuffer[4096];
	uiElement->callstack = wrenTraceGetCallStackString(vm, stackBuffer, sizeof(stackBuffer));
#endif
}

// UIRichLabel.setFont(font)
void wren_UIRichLabelSetFont(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setFont: element is Null");
		return;
	}
	WrenFontHandle* font                  = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetFont(font->resource);
}

// UIRichLabel.setBoldFont(font)
void wren_UIRichLabelSetBoldFont(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setBoldFont: element is Null");
		return;
	}
	WrenFontHandle* font                  = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetBoldFont(font->resource);
}

// UIRichLabel.setItalicFont(font)
void wren_UIRichLabelSetItalicFont(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setItalicFont: element is Null");
		return;
	}
	WrenFontHandle* font                  = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetItalicFont(font->resource);
}

// UIRichLabel.setBoldItalicFont(font)
void wren_UIRichLabelSetBoldItalicFont(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setBoldItalicFont: element is Null");
		return;
	}
	WrenFontHandle* font                  = static_cast<WrenFontHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetBoldItalicFont(font->resource);
}

// UIRichLabel.setTextColor(color)
void wren_UIRichLabelSetTextColor(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setTextColor: element is Null");
		return;
	}
	WrenVec4* color = static_cast<WrenVec4*>(wrenGetSlotForeign(vm, 1));
	Struktur::Util::Color rayColor{(unsigned char)color->value.r, (unsigned char)color->value.g,
	                               (unsigned char)color->value.b, (unsigned char)color->value.a};
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetTextColor(rayColor);
}

// UIRichLabel.setFontSize(size)
void wren_UIRichLabelSetFontSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setFontSize: element is Null");
		return;
	}
	float size                            = static_cast<float>(wrenGetSlotDouble(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetFontSize(size);
}

// UIRichLabel.setWordWrap(wordWrap)
void wren_UIRichLabelSetWordWrap(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setWordWrap: element is Null");
		return;
	}
	Struktur::UI::TextWrapping textWrapping = static_cast<Struktur::UI::TextWrapping>(wrenGetSlotDouble(vm, 1));
	Struktur::UI::UIRichLabel* richLabel    = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetWordWrap(textWrapping);
}

// UIRichLabel.setMarkupText(newMarkupText)
void wren_UIRichLabelSetMarkupText(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setMarkupText: element is Null");
		return;
	}
	const char* newMarkupText             = wrenGetSlotString(vm, 1);
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetMarkupText(newMarkupText);
}

// UIRichLabel.getMarkupText()
void wren_UIRichLabelGetMarkupText(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.getMarkupText: element is Null");
		return;
	}
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	wrenSetSlotString(vm, 0, richLabel->GetMarkupText().c_str());
}

// UIRichLabel.setIconAtlas(atlas)
void wren_UIRichLabelSetIconAtlas(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setIconAtlas: element is Null");
		return;
	}
	WrenIconAtlasHandle* atlasHandle      = static_cast<WrenIconAtlasHandle*>(wrenGetSlotForeign(vm, 1));
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetIconAtlas(atlasHandle->atlas);
}

// UIRichLabel.setVisibleGlyphCount(count)
void wren_UIRichLabelSetVisibleGlyphCount(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setVisibleGlyphCount: element is Null");
		return;
	}
	int count                             = (int)wrenGetSlotDouble(vm, 1);
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetVisibleGlyphCount(count);
}

// UIRichLabel.getContentHeight() -> Num
void wren_UIRichLabelGetContentHeight(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	auto* label = uiElement->element ? dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element) : nullptr;
	if (!label)
	{
		DEBUG_ERROR("UIRichLabel.getContentHeight: element is Null");
		wrenSetSlotDouble(vm, 0, 0.0);
		return;
	}
	wrenSetSlotDouble(vm, 0, (double)label->GetContentHeight());
}

// UIRichLabel.getGlyphCount() - total drawable glyph count (see GetRequiredQuadCount), for a Wren-side reveal
// loop to compare its own elapsed-time-driven count against (matching Godot's own
// visible_characters/text-length pattern for a typewriter effect).
void wren_UIRichLabelGetGlyphCount(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.getGlyphCount: element is Null");
		return;
	}
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	wrenSetSlotDouble(vm, 0, (double)richLabel->GetTotalGlyphCount());
}

// UIRichLabel.setAutoSize(enabled)
void wren_UIRichLabelSetAutoSize(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	auto* label = uiElement->element ? dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element) : nullptr;
	if (!label)
	{
		DEBUG_ERROR("UIRichLabel.setAutoSize: element is Null");
		return;
	}
	label->SetAutoSize(wrenGetSlotBool(vm, 1));
}

// UIRichLabel.setUseUnscaledTime(useUnscaled) - see UIRichLabel::SetUseUnscaledTime. Lets e.g. a main-menu
// label keep animating while gameplay time is paused/scaled, by reading GetTimeSystem().unscaledTime instead
// of scaledTime for its wave/shake/pulse/etc. uniforms.
void wren_UIRichLabelSetUseUnscaledTime(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.setUseUnscaledTime: element is Null");
		return;
	}
	bool useUnscaled                     = wrenGetSlotBool(vm, 1);
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	richLabel->SetUseUnscaledTime(useUnscaled);
}

void wren_UIRichLabelGetUseUnscaledTime(WrenVM* vm)
{
	WrenUIElement* uiElement = static_cast<WrenUIElement*>(wrenGetSlotForeign(vm, 0));
	if (!uiElement->element)
	{
		DEBUG_ERROR("UIRichLabel.getUseUnscaledTime: element is Null");
		return;
	}
	Struktur::UI::UIRichLabel* richLabel = dynamic_cast<Struktur::UI::UIRichLabel*>(uiElement->element);
	wrenSetSlotBool(vm, 0, richLabel->GetUseUnscaledTime());
}

WREN_BINDING_MODULE(UI)
{
	// NAVIGATION DIRECTION BINDINGS
	WREN_ENUM(registry, "ui", NavigationDirection, "Enum to set the navigation direction for UI Elements",
	          WREN_ENUM_PAIR("UP", Struktur::UI::NavigationDirection::UP),
	          WREN_ENUM_PAIR("DOWN", Struktur::UI::NavigationDirection::DOWN),
	          WREN_ENUM_PAIR("LEFT", Struktur::UI::NavigationDirection::LEFT),
	          WREN_ENUM_PAIR("RIGHT", Struktur::UI::NavigationDirection::RIGHT), );

	// TEXT ALIGNMENT BINDINGS
	WREN_ENUM(registry, "ui", TextAlignment, "Enum to set the text alignment for UI Labels",
	          WREN_ENUM_PAIR("LEFT", Struktur::UI::TextAlignment::LEFT),
	          WREN_ENUM_PAIR("CENTER", Struktur::UI::TextAlignment::CENTER),
	          WREN_ENUM_PAIR("RIGHT", Struktur::UI::TextAlignment::RIGHT),
	          WREN_ENUM_PAIR("JUSTIFY", Struktur::UI::TextAlignment::JUSTIFY), );

	// WORD WRAPPING BINDINGS
	WREN_ENUM(registry, "ui", TextWrapping, "Enum to set the text wrapping for UI Labels",
	          WREN_ENUM_PAIR("NONE", Struktur::UI::TextWrapping::NONE),
	          WREN_ENUM_PAIR("WORD_WRAP", Struktur::UI::TextWrapping::WORD_WRAP),
	          WREN_ENUM_PAIR("CHARACTER_WRAP", Struktur::UI::TextWrapping::CHARACTER_WRAP), );

	WREN_CLASS_STATIC(registry, "ui", "UIManager", "addUIElement(_)", wren_UIManagerAddUIElement,
	                  "Add a UI Element to the UI system.");
	WREN_CLASS_STATIC(registry, "ui", "UIManager", "removeUIElement(_)", wren_UIManagerRemoveUIElement,
	                  "Remove and clean up an element in the UI system.");
	WREN_CLASS_STATIC(registry, "ui", "UIManager", "setFocus(_)", wren_UIManagerSetFocus,
	                  "Will set the focus of the current element.");
	WREN_CLASS_STATIC(registry, "ui", "UIManager", "clearFocusElements()", wren_UIManagerClearFocusElements,
	                  "Clears the current focus (applied at the end of the UI update).");

	// Register Sound foreign class
	WREN_FOREIGN_CLASS(registry, "ui", "UIElement", wren_UIElementAllocate, wren_UIElementFinalize,
	                   "UI Element component");

	// Register instance methods
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "isVisible=(_)", wren_UIElementSetVisible,
	                  "Sets UI Element to be visible");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setVisible(_)", wren_UIElementSetVisible,
	                  "Sets UI Element to be visible");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "isVisible", wren_UIElementGetVisible,
	                  "Gets UI Element to be visible");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "IsEnabled=(_)", wren_UIElementSetEnabled,
	                  "Sets UI Element to be enabled");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "IsEnabled", wren_UIElementGetEnabled,
	                  "Gets UI Element to be enabled");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "IsFocusable=(_)", wren_UIElementSetFocusable,
	                  "Sets UI Element to be focusable");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setFocusable(_)", wren_UIElementSetFocusable,
	                  "Sets UI Element to be focusable");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "IsFocusable", wren_UIElementGetFocusable,
	                  "Gets UI Element to be focusable");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setPosition(_,_)", wren_UIElementSetPosition,
	                  "Sets the UI Elements position");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getPosition()", wren_UIElementGetPosition,
	                  "Gets the UI Elements position");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setAnchorPoint(_)", wren_UIElementSetAnchorPoint,
	                  "Sets the UI Elements anchor point");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setSize(_,_)", wren_UIElementSetSize,
	                  "Sets the UI Elements anchor point");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getSize()", wren_UIElementGetSize, "Gets the UI Elements size");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getBounds()", wren_UIElementGetBounds,
	                  "Gets the UI Elements bounds");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setTabIndex(_)", wren_UIElementSetTabIndex,
	                  "Sets the UI Elements tab index");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getTabIndex()", wren_UIElementGetTabIndex,
	                  "Gets the UI Elements tab index");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setNavigationNeighbor(_,_)", wren_UIElementSetNavigationNeighbor,
	                  "adds a UI Element as a navigation neighbor");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getNavigationNeighbor(_)", wren_UIElementGetNavigationNeighbor,
	                  "Gets a UI Element navigation neighbor from a direction");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getParent()", wren_UIElementGetParent,
	                  "Gets the UI Elements parent");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getChildren()", wren_UIElementGetChildren,
	                  "Sets the UI Elements children");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setZIndex(_)", wren_UIElementSetZIndex,
	                  "Sets the UI Elements Z index");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "getZIndex()", wren_UIElementGetZIndex,
	                  "Sets the UI Elements Z index");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setBatchRoot(_)", wren_UIElementSetBatchRoot,
	                  "Gives the UI Element (and its children) its own UI batch, drawn in z-index order among the others");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "isBatchRoot()", wren_UIElementIsBatchRoot,
	                  "Whether the UI Element has its own UI batch");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "addChild(_)", wren_UIElementAddChild,
	                  "Adds a UI Element to elements children");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "removeChild(_)", wren_UIElementRemoveChild,
	                  "Removes a UI Element from the children");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnClick(_)", wren_UIElementSetOnClick,
	                  "Sets the UI Elements on click callback");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnFocus(_)", wren_UIElementSetOnFocus,
	                  "Sets the UI Elements on focus callback");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnLoseFocus(_)", wren_UIElementSetOnLoseFocus,
	                  "Sets the UI Elements on lose focus callback");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnHover(_)", wren_UIElementSetOnHover,
	                  "Sets the UI Elements on hover callback");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnKeyPressed(_)", wren_UIElementSetOnKeyPressed,
	                  "Sets the UI Elements on key pressed callback");
	WREN_CLASS_METHOD(registry, "ui", "UIElement", "setOnActivate(_)", wren_UIElementSetOnActivate,
	                  "Sets the UI Elements on activate callback");
	// WREN_CLASS_METHOD("ui", "UIElement", "setOnEvent(_)", wren_UIElementSetOnEvent, "Sets the UI Elements on event
	// callback");

	// Register Quat foreign class
	WREN_FOREIGN_CLASS(registry, "ui", "UILabel", wren_UILabelAllocate, wren_UILabelFinalize, "UI Label component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UILabel", "UIElement");

	// Register constructors
	WREN_CONSTRUCTOR(registry, "ui", "UILabel", "new(_,_,_)", wren_UILabelNew,
	                 "Create UI Label with absolutePosition, relativePosition, labelText components");
	WREN_CONSTRUCTOR(registry, "ui", "UILabel", "new(_,_,_,_)", wren_UILabelNew,
	                 "Create UI Label with absolutePosition, relativePosition, labelText, fontSize components");

	// Register instance methods
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setFont(_)", wren_UILabelSetFont, "Sets the UI Labels Font");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setTextColor(_)", wren_UILabelSetTextColor,
	                  "Sets the UI Labels text color");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setAlignment(_)", wren_UILabelSetAlignment,
	                  "Sets the UI Labels alignment");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setFontSize(_)", wren_UILabelSetFontSize,
	                  "Sets the UI Labels font size");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setWordWrap(_)", wren_UILabelSetWordWrap,
	                  "Sets the UI Labels word wrap");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setText(_)", wren_UILabelSetText, "set the UI Labels text");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "getText()", wren_UILabelGetText, "get the UI Labels text");
	WREN_CLASS_METHOD(registry, "ui", "UILabel", "setBoundingBoxToText()", wren_UILabelSetBoundingBoxToText,
	                  "Will change the width and height to match the text");

	// Register Quat foreign class
	WREN_FOREIGN_CLASS(registry, "ui", "UIPanel", wren_UIPanelAllocate, wren_UIPanelFinalize, "UI Panel component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIPanel", "UIElement");

	// Register constructors
	WREN_CONSTRUCTOR(registry, "ui", "UIPanel", "new(_,_,_,_)", wren_UIPanelNew,
	                 "Create UI panel with absolutePosition, relativePosition, absoluteSize, relativeSize components");

	// Register instance methods
	WREN_CLASS_METHOD(registry, "ui", "UIPanel", "setBackgroundTexture(_)", wren_UIPanelSetBackgroundTexture,
	                  "Sets the UI Panels background texture");
	WREN_CLASS_METHOD(registry, "ui", "UIPanel", "ClearBackgroundTexture()", wren_UIPanelClearBackgroundTexture,
	                  "Clears the UI Panels background texture");
	WREN_CLASS_METHOD(registry, "ui", "UIPanel", "setBackgroundColor(_)", wren_UIPanelSetBackgroundColor,
	                  "Sets the UI Panels background color");
	WREN_CLASS_METHOD(registry, "ui", "UIPanel", "setBorderColor(_)", wren_UIPanelSetBorderColor,
	                  "Sets the UI Panels border color");
	WREN_CLASS_METHOD(registry, "ui", "UIPanel", "setBorderWidth(_)", wren_UIPanelSetBorderWidth,
	                  "Sets the UI Panels border width");

	// Register UIColor foreign class - minimal solid-color rect (see UIColor.h), for when you only want a color
	// fill without UIPanel's bundled texture/border support.
	WREN_FOREIGN_CLASS(registry, "ui", "UIColor", wren_UIColorAllocate, wren_UIColorFinalize,
	                   "UI minimal solid-color rect component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIColor", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIColor", "new(_,_,_,_)", wren_UIColorNew,
	                 "Create UIColor with absolutePosition, relativePosition, absoluteSize, relativeSize components");
	WREN_CLASS_METHOD(registry, "ui", "UIColor", "setColor(_)", wren_UIColorSetColor, "Sets the UIColor's color");

	// Register UIGradient foreign class - a rect filled with a linear gradient (see UIGradient.h)
	WREN_FOREIGN_CLASS(registry, "ui", "UIGradient", wren_UIGradientAllocate, wren_UIGradientFinalize,
	                   "UI linear gradient rect component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIGradient", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIGradient", "new(_,_,_,_)", wren_UIGradientNew,
	                 "Creates a gradient rect from position, anchor, size and relative size");
	WREN_CLASS_METHOD(registry, "ui", "UIGradient", "setStops(_,_)", wren_UIGradientSetStops,
	                  "Sets the colour stops: a list of positions 0..1 and a list of Vec4 colours");
	WREN_CLASS_METHOD(registry, "ui", "UIGradient", "setVertical(_)", wren_UIGradientSetVertical,
	                  "Runs the gradient top to bottom instead of left to right");
	WREN_CLASS_METHOD(registry, "ui", "UIGradient", "setRepeat(_)", wren_UIGradientSetRepeat,
	                  "Repeats the stops as a tile this many pixels long (0 = span the whole rect)");
	WREN_CLASS_METHOD(registry, "ui", "UIGradient", "setScroll(_,_)", wren_UIGradientSetScroll,
	                  "Slides a repeating gradient: pixels per second and starting offset");

	// Register UIBackdrop foreign class - the blurred game picture (see UIBackdrop.h)
	WREN_FOREIGN_CLASS(registry, "ui", "UIBackdrop", wren_UIBackdropAllocate, wren_UIBackdropFinalize,
	                   "The game's picture blurred, inside a rounded box: frosted glass behind UI.");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIBackdrop", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIBackdrop", "new(_,_,_,_)", wren_UIBackdropNew,
	                 "Creates a backdrop: position (pixels, percent), size (pixels, percent)");
	WREN_CLASS_METHOD(registry, "ui", "UIBackdrop", "setCornerRadius(_)", wren_UIBackdropSetCornerRadius,
	                  "Rounds the corners, in UI pixels");
	WREN_CLASS_METHOD(registry, "ui", "UIBackdrop", "setLens(_,_,_)", wren_UIBackdropSetLens,
	                  "Fringe width (UI pixels), bend (fraction) and calm radius (0 centre, 1 corner)");
	WREN_CLASS_METHOD(registry, "ui", "UIBackdrop", "setSharp(_)", wren_UIBackdropSetSharp,
	                  "True shows the game's picture unblurred, so only the lens changes it");
	WREN_CLASS_METHOD(registry, "ui", "UIBackdrop", "setFadeIn(_)", wren_UIBackdropSetFadeIn,
	                  "Seconds to fade in, on unscaled time");
	WREN_CLASS_STATIC(registry, "ui", "UIBackdrop", "setLook(_,_,_)", wren_UIBackdropSetLook,
	                  "Blur sigma (UI pixels) and the two fringe colours (Vec4), for every backdrop");

	// Register UIShadow foreign class - a soft-edged rounded box (see UIShadow.h)
	WREN_FOREIGN_CLASS(registry, "ui", "UIShadow", wren_UIShadowAllocate, wren_UIShadowFinalize,
	                   "A rounded box with a Gaussian-soft edge, for drop shadows and glows.");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIShadow", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIShadow", "new(_,_,_,_)", wren_UIShadowNew,
	                 "Creates a shadow: position (pixels, percent), size (pixels, percent)");
	WREN_CLASS_METHOD(registry, "ui", "UIShadow", "setColor(_)", wren_UIShadowSetColor, "Sets the colour (Vec4)");
	WREN_CLASS_METHOD(registry, "ui", "UIShadow", "setShape(_,_)", wren_UIShadowSetShape,
	                  "Corner radius and softness (sigma), in UI pixels");

	// Register UITexture foreign class - minimal textured rect (see UITexture.h), for when you only want a
	// texture without UIPanel's bundled solid-color/border support.
	WREN_FOREIGN_CLASS(registry, "ui", "UITexture", wren_UITextureAllocate, wren_UITextureFinalize,
	                   "UI minimal textured rect component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UITexture", "UIElement");
	WREN_CONSTRUCTOR(
	    registry, "ui", "UITexture", "new(_,_,_,_)", wren_UITextureNew,
	    "Create UITexture with absolutePosition, relativePosition, absoluteSize, relativeSize components");
	WREN_CLASS_METHOD(registry, "ui", "UITexture", "setTexture(_)", wren_UITextureSetTexture,
	                  "Sets the UITexture's texture");
	WREN_CLASS_METHOD(registry, "ui", "UITexture", "setTint(_)", wren_UITextureSetTint,
	                  "Sets the UITexture's tint color");
	WREN_CLASS_METHOD(registry, "ui", "UITexture", "setSourceRect(_,_,_,_)", wren_UITextureSetSourceRect,
	                  "Draws only this pixel-space region (x, y, width, height) of the texture, e.g. one sprite-sheet frame");
	WREN_CLASS_METHOD(registry, "ui", "UITexture", "clearSourceRect()", wren_UITextureClearSourceRect,
	                  "Draws the whole texture again");

	// Register UIInputHint - a button prompt for an action that shows the art for whichever binding the player would
	// use right now (keyboard/mouse or pad) - see UIInputHint.h.
	WREN_FOREIGN_CLASS(registry, "ui", "UIInputHint", wren_UIInputHintAllocate, wren_UIInputHintFinalize,
	                   "UI button prompt for an input action");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIInputHint", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIInputHint", "new(_,_,_)", wren_UIInputHintNew,
	                 "Create UIInputHint with absolutePosition, relativePosition, action (e.g. \"UIAccept\", \"UITab:negative\")");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setAction(_)", wren_UIInputHintSetAction,
	                  "Sets the action (or \"Action:part\") whose button is shown");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setLabel(_)", wren_UIInputHintSetLabel,
	                  "Sets the text shown after the button");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setFont(_)", wren_UIInputHintSetFont, "Sets the label font");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setFontSize(_)", wren_UIInputHintSetFontSize,
	                  "Sets the label font size");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setGlyphScale(_)", wren_UIInputHintSetGlyphScale,
	                  "Sets the whole-number scale the button art is drawn at");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setSpacing(_,_)", wren_UIInputHintSetSpacing,
	                  "Sets the gap between buttons and the gap before the label, in pixels");
	WREN_CLASS_METHOD(registry, "ui", "UIInputHint", "setTextColor(_)", wren_UIInputHintSetTextColor,
	                  "Sets the label color");
	WREN_CLASS_STATIC(registry, "ui", "InputGlyphs", "load(_)", wren_InputGlyphsLoad,
	                  "Loads the button-art map (JSON) that input hints resolve against");

	// Register UINineSlice foreign class - a texture drawn as a nine-slice/9-patch (see UINineSlice.h): corners
	// keep their native pixel size, edges/center stretch to fill the rest.
	WREN_FOREIGN_CLASS(registry, "ui", "UINineSlice", wren_UINineSliceAllocate, wren_UINineSliceFinalize,
	                   "UI nine-slice/9-patch textured rect component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UINineSlice", "UIElement");
	WREN_CONSTRUCTOR(
	    registry, "ui", "UINineSlice", "new(_,_,_,_)", wren_UINineSliceNew,
	    "Create UINineSlice with absolutePosition, relativePosition, absoluteSize, relativeSize components");
	WREN_CLASS_METHOD(registry, "ui", "UINineSlice", "setTexture(_)", wren_UINineSliceSetTexture,
	                  "Sets the UINineSlice's texture");
	WREN_CLASS_METHOD(registry, "ui", "UINineSlice", "setTint(_)", wren_UINineSliceSetTint,
	                  "Sets the UINineSlice's tint color");
	WREN_CLASS_METHOD(registry, "ui", "UINineSlice", "setBorder(_,_,_,_)", wren_UINineSliceSetBorder,
	                  "Sets the border insets (left, right, top, bottom), in source-texture pixel space, that stay "
	                  "fixed-size on screen while the edges/center stretch to fill the rest");
	WREN_CLASS_METHOD(registry, "ui", "UINineSlice", "setScale(_)", wren_UINineSliceSetScale,
	                  "Draws the border's corners/edges at this many screen pixels per source pixel (e.g. 4 for "
	                  "16px pixel art)");

	// Register UIBorder foreign class - minimal border outline (see UIBorder.h), for when you only want a border
	// without UIPanel's bundled solid-color/texture support.
	WREN_FOREIGN_CLASS(registry, "ui", "UIBorder", wren_UIBorderAllocate, wren_UIBorderFinalize,
	                   "UI minimal border outline component");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIBorder", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIBorder", "new(_,_,_,_)", wren_UIBorderNew,
	                 "Create UIBorder with absolutePosition, relativePosition, absoluteSize, relativeSize components");
	WREN_CLASS_METHOD(registry, "ui", "UIBorder", "setColor(_)", wren_UIBorderSetColor, "Sets the UIBorder's color");
	WREN_CLASS_METHOD(registry, "ui", "UIBorder", "setWidth(_)", wren_UIBorderSetWidth, "Sets the UIBorder's width");

	// Register IconAtlas foreign class - not a UIElement, just a name->rect data table over a texture (see
	// IconAtlas.h) that UIRichLabel.setIconAtlas copies out of.
	WREN_FOREIGN_CLASS(registry, "ui", "IconAtlas", wren_IconAtlasAllocate, wren_IconAtlasFinalize,
	                   "Named-icon lookup table over a texture, for UIRichLabel's [icon=name] tags");
	WREN_CONSTRUCTOR(registry, "ui", "IconAtlas", "new()", wren_IconAtlasNew, "Create an empty IconAtlas");
	WREN_CLASS_METHOD(registry, "ui", "IconAtlas", "setTexture(_)", wren_IconAtlasSetTexture,
	                  "Sets the texture this atlas's icons are sub-rects of");
	WREN_CLASS_METHOD(registry, "ui", "IconAtlas", "addIcon(_,_,_,_,_)", wren_IconAtlasAddIcon,
	                  "Registers name -> a pixel-space (x, y, width, height) sub-rect of the atlas texture");

	// Register UIRichLabel foreign class - markup-driven text ([b]/[i]/[color=#rrggbb]/[icon=name], see
	// Text::ParseMarkup), a sibling to UILabel rather than a subclass of it (see UIRichLabel.h's class
	// comment for why).
	WREN_FOREIGN_CLASS(registry, "ui", "UIRichLabel", wren_UIRichLabelAllocate, wren_UIRichLabelFinalize,
	                   "Markup-driven UI Label component supporting inline bold/italic/color/icon formatting");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIRichLabel", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIRichLabel", "new(_,_,_)", wren_UIRichLabelNew,
	                 "Create UIRichLabel with absolutePosition, relativePosition, markupText components");
	WREN_CONSTRUCTOR(registry, "ui", "UIRichLabel", "new(_,_,_,_)", wren_UIRichLabelNew,
	                 "Create UIRichLabel with absolutePosition, relativePosition, markupText, fontSize components");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setFont(_)", wren_UIRichLabelSetFont,
	                  "Sets the UIRichLabel's regular-style font");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setBoldFont(_)", wren_UIRichLabelSetBoldFont,
	                  "Sets the font used for [b] runs");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setItalicFont(_)", wren_UIRichLabelSetItalicFont,
	                  "Sets the font used for [i] runs");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setBoldItalicFont(_)", wren_UIRichLabelSetBoldItalicFont,
	                  "Sets the font used for [b][i] runs");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setTextColor(_)", wren_UIRichLabelSetTextColor,
	                  "Sets the UIRichLabel's base text color (the color runs without an explicit [color=] use)");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setFontSize(_)", wren_UIRichLabelSetFontSize,
	                  "Sets the UIRichLabel's font size");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setWordWrap(_)", wren_UIRichLabelSetWordWrap,
	                  "Sets the UIRichLabel's word wrap");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setMarkupText(_)", wren_UIRichLabelSetMarkupText,
	                  "Sets the UIRichLabel's markup text");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "getMarkupText()", wren_UIRichLabelGetMarkupText,
	                  "Gets the UIRichLabel's markup text");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setIconAtlas(_)", wren_UIRichLabelSetIconAtlas,
	                  "Sets the IconAtlas [icon=name] tags resolve against");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setVisibleGlyphCount(_)", wren_UIRichLabelSetVisibleGlyphCount,
	                  "Caps rendering to the first N drawable glyphs, for a typewriter/reveal effect - negative "
	                  "means show everything");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "getContentHeight()", wren_UIRichLabelGetContentHeight,
	                  "Gets the height the wrapped text needs at the label's current width, for a box that grows to fit");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "getGlyphCount()", wren_UIRichLabelGetGlyphCount,
	                  "Gets the total drawable glyph count, for a reveal loop to compare its progress against");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setAutoSize(_)", wren_UIRichLabelSetAutoSize,
	                  "Sizes the label to its content (unwrapped labels), so its anchor point keeps it aligned");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "setUseUnscaledTime(_)", wren_UIRichLabelSetUseUnscaledTime,
	                  "Sets whether wave/shake/pulse/etc. animation follows unscaled (real) time instead of "
	                  "scaled game time - true keeps animating through a pause or slow-mo");
	WREN_CLASS_METHOD(registry, "ui", "UIRichLabel", "getUseUnscaledTime()", wren_UIRichLabelGetUseUnscaledTime,
	                  "Gets whether this label's animation follows unscaled time");

	// Register UIClip foreign class - masks its children to its own bounds (see UIClip.h), no scroll logic.
	WREN_FOREIGN_CLASS(registry, "ui", "UIClip", wren_UIClipAllocate, wren_UIClipFinalize,
	                   "UI element that masks its children to its own bounds");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIClip", "UIElement");
	WREN_CONSTRUCTOR(registry, "ui", "UIClip", "new(_,_,_,_)", wren_UIClipNew,
	                 "Create UIClip with absolutePosition, relativePosition, absoluteSize, relativeSize components");

	// Register UIScroll foreign class - adds per-axis scrolling, camera-style deadzone focus-follow, and a
	// two-way scroll-indicator sync on top of UIClip's masking (see UIScroll.h).
	WREN_FOREIGN_CLASS(registry, "ui", "UIScroll", wren_UIScrollAllocate, wren_UIScrollFinalize,
	                   "UI element that adds scrolling on top of UIClip's masking");
	WREN_CLASS_INHERITANCE(registry, "ui", "UIScroll", "UIClip");
	WREN_CONSTRUCTOR(registry, "ui", "UIScroll", "new(_,_,_,_)", wren_UIScrollNew,
	                 "Create UIScroll with absolutePosition, relativePosition, absoluteSize, relativeSize components");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setVerticalScrollEnabled(_)",
	                  wren_UIScrollSetVerticalScrollEnabled, "Opts into vertical scrolling (default false)");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setHorizontalScrollEnabled(_)",
	                  wren_UIScrollSetHorizontalScrollEnabled, "Opts into horizontal scrolling (default false)");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setScrollOffset(_)", wren_UIScrollSetScrollOffset,
	                  "Sets the scroll offset directly (clamped to content bounds)");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "getScrollOffset()", wren_UIScrollGetScrollOffset,
	                  "Gets the current scroll offset");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "getContentSize()", wren_UIScrollGetContentSize,
	                  "Gets the combined extent of this element's direct children");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setFocusDeadzone(_)", wren_UIScrollSetFocusDeadzone,
	                  "Sets the camera-style focus-follow deadzone band");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setFocusDamping(_)", wren_UIScrollSetFocusDamping,
	                  "Sets the camera-style focus-follow lerp damping rate");
	WREN_CLASS_METHOD(registry, "ui", "UIScroll", "setScrollIndicator(_)", wren_UIScrollSetScrollIndicator,
	                  "Sets a UIElement (typically a UIPanel) to two-way sync as this scroll's thumb/indicator");
}

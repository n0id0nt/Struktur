#include "Input.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_touch.h>

#include <cmath>
#include <utility>

#include "InputConfigLoader.h"
#include "InputMaps.h"

// SDL3 identifies gamepads by a (non-sequential) joystick instance ID rather than a flat 0-based index, so this
// re-derives "the Nth currently connected gamepad" from SDL_GetGamepads()'s list.
static SDL_JoystickID GetGamepadInstanceIdAtIndex(int index)
{
	int count                = 0;
	SDL_JoystickID* gamepads = ::SDL_GetGamepads(&count);
	SDL_JoystickID result    = 0;
	if (gamepads && index >= 0 && index < count)
	{
		result = gamepads[index];
	}
	if (gamepads)
	{
		::SDL_free(gamepads);
	}
	return result;
}

static Struktur::Input::InputComponent ToInputComponent(Struktur::Input::Input::Axis2Component axis)
{
	using Axis2Component = Struktur::Input::Input::Axis2Component;
	using Struktur::Input::InputComponent;
	switch (axis)
	{
		case Axis2Component::Up:
			return InputComponent::Up;
		case Axis2Component::Down:
			return InputComponent::Down;
		case Axis2Component::Left:
			return InputComponent::Left;
		case Axis2Component::Right:
			return InputComponent::Right;
		default:
			return InputComponent::None;
	}
}

namespace Struktur::Input
{

// ============================================================================
// CONSTRUCTOR & LIFECYCLE
// ============================================================================

Input::Input(int gamepadIndex)
    : m_deadzone(0.0f),
      m_gamepadIndex(gamepadIndex)
{
	// SDL3 only auto-initializes the video subsystem (from SDL_CreateWindow) - nothing else in the engine calls
	// SDL_Init, so without this SDL_GetGamepads() always reports zero devices and no controller ever connects.
	// Ref-counted by SDL, so balancing it with SDL_QuitSubSystem in the destructor is safe.
	if (!::SDL_InitSubSystem(SDL_INIT_GAMEPAD))
	{
		DEBUG_ERROR("Failed to initialize SDL gamepad subsystem: %s", ::SDL_GetError());
	}

	RefreshGamepads();
	if (!m_sdlGamepad)
	{
		DEBUG_WARNING("No gamepad connected.");
	}

	RegisterDefaultUIBindings();
}

void Input::RegisterDefaultUIBindings()
{
	// Mirrors InputConfig.json's own UIDir/UITab/UIAccept/UICancel bindings (assets/Settings/InputBindings/
	// InputConfig.json) - a successfully-loaded config's own entries for these names simply overwrite these
	// afterward. Deliberately real SDL enum constants directly rather than routing through InputMaps' string
	// parsing (that layer exists for the JSON loader's benefit, not needed for a fixed C++-side default set).
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_AXIS_LEFTX, Axis2Direction::X);
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_AXIS_LEFTY, Axis2Direction::Y);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_UP, Axis2Component::Up);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_W, Axis2Component::Up);
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_BUTTON_DPAD_UP, Axis2Component::Up);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_DOWN, Axis2Component::Down);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_S, Axis2Component::Down);
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_BUTTON_DPAD_DOWN, Axis2Component::Down);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_LEFT, Axis2Component::Left);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_A, Axis2Component::Left);
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_BUTTON_DPAD_LEFT, Axis2Component::Left);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_RIGHT, Axis2Component::Right);
	CreateAxis2Binding("UIDir", SDL_SCANCODE_D, Axis2Component::Right);
	CreateAxis2Binding("UIDir", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Axis2Component::Right);

	CreateAxisBinding("UITab", SDL_SCANCODE_Q, AxisComponent::Negative);
	CreateAxisBinding("UITab", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, AxisComponent::Negative);
	CreateAxisBinding("UITab", SDL_SCANCODE_E, AxisComponent::Positive);
	CreateAxisBinding("UITab", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, AxisComponent::Positive);

	CreateButtonBinding("UIAccept", SDL_SCANCODE_SPACE);
	CreateButtonBinding("UIAccept", SDL_SCANCODE_RETURN);
	CreateButtonBinding("UIAccept", SDL_GAMEPAD_BUTTON_SOUTH);
	// Click/tap activates the hovered element the same way Space/Enter/GamepadA activates the focused one - see
	// the pointer design's own reasoning (PointerButton, UIManager's hover/click wiring) for why this shares
	// UIAccept rather than being a separate action.
	CreateButtonBinding("UIAccept", PointerButton::Primary);

	CreateButtonBinding("UICancel", SDL_SCANCODE_ESCAPE);
	CreateButtonBinding("UICancel", SDL_GAMEPAD_BUTTON_EAST);
}

Input::~Input()
{
	Clear();
	for (auto& [id, gamepad] : m_openGamepads)
	{
		::SDL_CloseGamepad(gamepad);
	}
	m_openGamepads.clear();
	m_sdlGamepad = nullptr;
	::SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void Input::Update()
{
	RefreshGamepads();

	// Rotate snapshots so IsKeyJustPressed/IsKeyJustReleased can diff "this frame" against "last frame".
	m_prevKeyboardState       = m_currKeyboardState;
	int numKeys               = 0;
	const bool* keyboardState = ::SDL_GetKeyboardState(&numKeys);
	for (int i = 0; i < (int)m_currKeyboardState.size() && i < numKeys; ++i)
	{
		m_ignoredKeys[i]       = keyboardState[i] && (!m_view.keysAllowed || m_ignoredKeys[i]);
		m_currKeyboardState[i] = keyboardState[i] && !m_ignoredKeys[i] && m_view.keysAllowed;
	}

	// Same rotation for gamepad buttons, so IsControllerButtonJustPressed/Released can edge-detect too.
	// LEFT_TRIGGER/RIGHT_TRIGGER are excluded - they're analog axes in SDL3 (SDL_GAMEPAD_AXIS_LEFT/RIGHT_TRIGGER),
	// not digital buttons; GetControllerAxisValue() is the correct query for those.
	static const SDL_GamepadButton kAllButtons[] = {
	    SDL_GAMEPAD_BUTTON_DPAD_UP,        SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
	    SDL_GAMEPAD_BUTTON_DPAD_LEFT,      SDL_GAMEPAD_BUTTON_NORTH,      SDL_GAMEPAD_BUTTON_EAST,
	    SDL_GAMEPAD_BUTTON_SOUTH,          SDL_GAMEPAD_BUTTON_WEST,       SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
	    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK,       SDL_GAMEPAD_BUTTON_GUIDE,
	    SDL_GAMEPAD_BUTTON_START,          SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
	};
	for (SDL_GamepadButton button : kAllButtons)
	{
		m_prevControllerButtons[button] = m_currControllerButtons[button];
		const bool held                    = m_sdlGamepad && ::SDL_GetGamepadButton(m_sdlGamepad, button);
		m_ignoredControllerButtons[button] = held && (!m_view.keysAllowed || m_ignoredControllerButtons[button]);
		m_currControllerButtons[button]    = IsControllerButtonDown(button);
	}
	if (!m_view.keysAllowed)
	{
		// No release edges: most actions fire on release, so losing focus must not look like letting go.
		m_prevKeyboardState.fill(false);
		m_prevControllerButtons.clear();
		m_typedText.clear();
	}

	// Pointer - mouse position/buttons are polled here (SDL3's SDL_GetMouseState is a live global query, same
	// shape as SDL_GetKeyboardState above), touch position/down-state is instead accumulated from HandleEvent
	// (SDL3 only reports touch through the event stream, no equivalent poll function) and simply left alone
	// here while a touch is active, so a platform's synthetic touch-driven mouse events (many platforms emit
	// these by default) can't fight the real touch position for control of m_pointerPosition within one frame.
	m_prevPointerButtons = m_currPointerButtons;
	const bool touchFrame = m_hasActiveTouch || m_touchPressedSinceUpdate || m_touchReleasedSinceUpdate || m_touchReleasePending;
	if (!touchFrame)
	{
		float mouseX = 0.0f, mouseY = 0.0f;
		SDL_MouseButtonFlags buttons = ::SDL_GetMouseState(&mouseX, &mouseY);
		m_pointerPosition           = glm::vec2(mouseX, mouseY);
		m_currPointerButtons[(size_t)PointerButton::Primary]   = (buttons & SDL_BUTTON_LMASK) != 0;
		m_currPointerButtons[(size_t)PointerButton::Secondary] = (buttons & SDL_BUTTON_RMASK) != 0;
		m_currPointerButtons[(size_t)PointerButton::Middle]    = (buttons & SDL_BUTTON_MMASK) != 0;
	}
	else
	{
		// HandleEvent runs before Update, so a finger's press and release are set here, after the snapshot above, for
		// them to show as edges (just pressed, just released) the way the mouse's do. The mouse isn't polled on these
		// frames: its position isn't where the finger was, and the release needs to land on the button that was touched.
		m_currPointerButtons[(size_t)PointerButton::Primary] = m_touchDown || m_touchPressedSinceUpdate;
	}
	m_touchReleasePending      = m_touchPressedSinceUpdate && !m_touchDown;
	m_touchPressedSinceUpdate  = false;
	m_touchReleasedSinceUpdate = false;

	for (size_t button = 0; button < m_currPointerButtons.size(); ++button)
	{
		const bool held                 = m_currPointerButtons[button];
		m_ignoredPointerButtons[button] = held && (!m_view.pointerAllowed || m_ignoredPointerButtons[button]);
		if (m_ignoredPointerButtons[button])
		{
			m_currPointerButtons[button] = false;
		}
	}
	if (!m_view.pointerAllowed)
	{
		m_prevPointerButtons.fill(false);
	}
	m_pointerMoved = m_view.pointerAllowed && m_pointerSeen && m_pointerPosition != m_lastGamePointer;
	if (m_view.pointerAllowed)
	{
		m_lastGamePointer = m_pointerPosition;
		m_pointerSeen     = true;
	}

	// Raw stick/trigger positions (no deadzone - the hint threshold is far past any deadzone anyway).
	m_prevAxes = m_currAxes;
	for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis)
	{
		m_currAxes[axis] = m_sdlGamepad && m_view.keysAllowed
		                       ? ::SDL_GetGamepadAxis(m_sdlGamepad, (SDL_GamepadAxis)axis) / 32767.0f
		                       : 0.0f;
	}

	TrackDeviceAndLastUsed();
	m_prevPointerPosition = m_pointerPosition;
}

// ============================================================================
// BUTTON HINTS
// ============================================================================

// A stick/trigger has to travel this far (of its -1..1 range) before it counts as "used" for hints - well past
// any sane deadzone, so resting-stick drift never flips the shown device. Same idea as HasGamepadActivity's
// threshold, as an edge rather than a level.
static constexpr float kHintAxisThreshold = 0.5f;
// Mouse travel in one frame (window pixels) that counts as using the mouse - small jitter is ignored.
static constexpr float kHintPointerTravel = 3.0f;

void Input::AddDisplaySource(const std::string& input, InputSource source)
{
	std::vector<InputSource>& sources = m_displaySources[input];
	if (std::find(sources.begin(), sources.end(), source) == sources.end())
	{
		sources.push_back(source);
		BumpHintRevision();
	}
}

void Input::ClearBinding(const std::string& input)
{
	m_buttonBindings.erase(input);
	m_variableBindings.erase(input);
	m_axisBindings.erase(input);
	m_axis2Bindings.erase(input);
	m_displaySources.erase(input);
	m_lastUsedRank.erase(input);
	BumpHintRevision();
}

void Input::SetActiveDevice(InputDevice device)
{
	if (m_activeDevice != device)
	{
		m_activeDevice = device;
		BumpHintRevision();
	}
}

void Input::DebugForceDevice(std::optional<InputDevice> device)
{
	m_forcedDevice = device;
	BumpHintRevision();
}

void Input::DebugForceGamepadFamily(std::optional<GamepadFamily> family)
{
	m_forcedFamily = family;
	BumpHintRevision();
}

bool Input::AxisCrossedThreshold(SDL_GamepadAxis axis) const
{
	return std::abs(m_currAxes[axis]) > kHintAxisThreshold && std::abs(m_prevAxes[axis]) <= kHintAxisThreshold;
}

bool Input::SourceFiredThisFrame(const InputSource& source) const
{
	switch (source.kind)
	{
		case InputSourceKind::Key:
			return m_currKeyboardState[source.code] && !m_prevKeyboardState[source.code];
		case InputSourceKind::PointerButton:
			return m_currPointerButtons[source.code] && !m_prevPointerButtons[source.code];
		case InputSourceKind::GamepadButton:
		{
			auto curr = m_currControllerButtons.find((SDL_GamepadButton)source.code);
			auto prev = m_prevControllerButtons.find((SDL_GamepadButton)source.code);
			return curr != m_currControllerButtons.end() && curr->second &&
			       !(prev != m_prevControllerButtons.end() && prev->second);
		}
		case InputSourceKind::GamepadAxis:
			return AxisCrossedThreshold((SDL_GamepadAxis)source.code);
	}
	return false;
}

void Input::TrackDeviceAndLastUsed()
{
	// Which device did something this frame. Keyboard/mouse first: if both happen in one frame, the pad wins below,
	// which only matters for a single frame either way.
	bool keyboardMouseUsed = false;
	for (size_t key = 0; key < m_currKeyboardState.size() && !keyboardMouseUsed; ++key)
	{
		keyboardMouseUsed = m_currKeyboardState[key] && !m_prevKeyboardState[key];
	}
	for (size_t button = 0; button < m_currPointerButtons.size() && !keyboardMouseUsed; ++button)
	{
		keyboardMouseUsed = m_currPointerButtons[button] && !m_prevPointerButtons[button];
	}
	if (!keyboardMouseUsed && m_view.pointerAllowed)
	{
		glm::vec2 travel  = m_pointerPosition - m_prevPointerPosition;
		keyboardMouseUsed = std::abs(travel.x) + std::abs(travel.y) > kHintPointerTravel;
	}

	bool gamepadUsed = false;
	if (m_sdlGamepad && m_view.keysAllowed)
	{
		for (const auto& [button, down] : m_currControllerButtons)
		{
			auto prev = m_prevControllerButtons.find(button);
			if (down && !(prev != m_prevControllerButtons.end() && prev->second))
			{
				gamepadUsed = true;
				break;
			}
		}
		for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT && !gamepadUsed; ++axis)
		{
			gamepadUsed = AxisCrossedThreshold((SDL_GamepadAxis)axis);
		}
	}

	if (keyboardMouseUsed)
	{
		SetActiveDevice(InputDevice::KeyboardMouse);
	}
	if (gamepadUsed)
	{
		SetActiveDevice(InputDevice::Gamepad);
	}
	if (!keyboardMouseUsed && !gamepadUsed)
	{
		return;
	}

	// Which binding of each action fired - remembered as its rank among that device's bindings for the same part
	// of the action, so the hint can show the same "set" (W/A/S/D vs the arrows) for every part.
	for (const auto& [action, sources] : m_displaySources)
	{
		for (const InputSource& source : sources)
		{
			if (!SourceFiredThisFrame(source))
			{
				continue;
			}
			InputDevice device = source.Device();
			// The first part of the action this source drives (a Y stick axis ranks against Up's bindings).
			InputComponent part = InputComponent::None;
			for (InputComponent component : ActionComponents(sources))
			{
				if (Covers(source, component))
				{
					part = component;
					break;
				}
			}
			uint8_t rank = 0;
			for (const InputSource& other : sources)
			{
				if (other == source)
				{
					break;
				}
				if (other.Device() == device && Covers(other, part))
				{
					++rank;
				}
			}
			auto [it, inserted] = m_lastUsedRank.try_emplace(action, std::array<uint8_t, 2>{0, 0});
			uint8_t& stored     = it->second[(size_t)device];
			if (stored != rank)
			{
				stored = rank;
				BumpHintRevision();
			}
			break;
		}
	}
}

std::vector<InputComponent> Input::ActionComponents(const std::vector<InputSource>& sources)
{
	bool isAxis2 = false;
	bool isAxis  = false;
	for (const InputSource& source : sources)
	{
		switch (source.component)
		{
			case InputComponent::Up:
			case InputComponent::Down:
			case InputComponent::Left:
			case InputComponent::Right:
			case InputComponent::X:
			case InputComponent::Y:
				isAxis2 = true;
				break;
			case InputComponent::Negative:
			case InputComponent::Positive:
				isAxis = true;
				break;
			default:
				break;
		}
	}
	if (isAxis2)
	{
		return {InputComponent::Up, InputComponent::Left, InputComponent::Down, InputComponent::Right};
	}
	if (isAxis)
	{
		return {InputComponent::Negative, InputComponent::Positive};
	}
	return {InputComponent::None};
}

bool Input::Covers(const InputSource& source, InputComponent want)
{
	if (source.component == want)
	{
		return true;
	}
	switch (want)
	{
		case InputComponent::Up:
		case InputComponent::Down:
			return source.component == InputComponent::Y;
		case InputComponent::Left:
		case InputComponent::Right:
			return source.component == InputComponent::X;
		case InputComponent::Negative:
		case InputComponent::Positive:
			// A stick bound to a whole 1D axis drives both of its sides.
			return source.kind == InputSourceKind::GamepadAxis && source.component == InputComponent::None;
		default:
			return false;
	}
}

std::vector<InputSource> Input::GetHintSources(const std::string& action, InputComponent component) const
{
	std::vector<InputSource> result;
	auto it = m_displaySources.find(action);
	if (it == m_displaySources.end())
	{
		return result;
	}
	const std::vector<InputSource>& sources = it->second;
	InputDevice device                      = GetActiveDevice();

	uint8_t rank = 0;
	auto rankIt  = m_lastUsedRank.find(action);
	if (rankIt != m_lastUsedRank.end())
	{
		rank = rankIt->second[(size_t)device];
	}

	std::vector<InputComponent> parts =
	    component == InputComponent::None ? ActionComponents(sources) : std::vector<InputComponent>{component};
	for (InputComponent part : parts)
	{
		// This device's bindings for the part, in config order; the remembered rank picks one (clamped, since
		// another part may have fewer bindings).
		std::vector<const InputSource*> candidates;
		for (const InputSource& source : sources)
		{
			if (source.Device() == device && Covers(source, part))
			{
				candidates.push_back(&source);
			}
		}
		if (candidates.empty())
		{
			continue;
		}
		InputSource chosen = *candidates[std::min<size_t>(rank, candidates.size() - 1)];
		// Report the part this entry stands for, so a Y stick axis asked for as "Up" reads as Up.
		if (chosen.component == InputComponent::X || chosen.component == InputComponent::Y ||
		    chosen.component == InputComponent::None)
		{
			chosen.component = part == InputComponent::None ? chosen.component : part;
		}
		result.push_back(chosen);
	}
	return result;
}

InputComponent Input::ParseInputComponent(const std::string& component)
{
	static const std::unordered_map<std::string, InputComponent> kComponents = {
	    {"", InputComponent::None},          {"negative", InputComponent::Negative},
	    {"positive", InputComponent::Positive}, {"up", InputComponent::Up},
	    {"down", InputComponent::Down},      {"left", InputComponent::Left},
	    {"right", InputComponent::Right},
	};
	auto it = kComponents.find(component);
	return it != kComponents.end() ? it->second : InputComponent::None;
}

void Input::Clear()
{
	m_buttonBindings.clear();
	m_variableBindings.clear();
	m_axisBindings.clear();
	m_axis2Bindings.clear();
	m_displaySources.clear();
	m_lastUsedRank.clear();
	m_deadzone = 0.0f;
	BumpHintRevision();

	// Re-establish the reserved UI action names immediately, not just once at construction -
	// InputConfigLoader::LoadFromFile calls Clear() right before loading a config file's own bindings
	// (InputConfigLoader.cpp), and if that file turns out to be missing its "inputs" array (or isn't found at
	// all), LoadFromFile bails out having already wiped everything Clear() just did. Re-registering here means
	// UIDir/UITab/UIAccept/UICancel survive that specific failure too, not only "the config load was never
	// attempted at all" (Game.start() erroring out before reaching Input.loadInputBindings). A config that DOES
	// define these names simply overwrites the defaults again right after, same as always.
	RegisterDefaultUIBindings();
}

// ============================================================================
// LOADING
// ============================================================================

void Input::LoadInputBindings(const std::string& file)
{
	// Delegate to InputConfigLoader
	if (!InputConfigLoader::LoadFromFile(*this, file))
	{
		DEBUG_ERROR("Failed to load input bindings from: %s", file);
	}
}

// ============================================================================
// GAMEPAD MANAGEMENT
// ============================================================================

void Input::SetGamepadIndex(int index)
{
	m_gamepadIndex = index;
	auto it        = m_openGamepads.find(GetGamepadInstanceIdAtIndex(m_gamepadIndex));
	SetActiveGamepad(it != m_openGamepads.end() ? it->second : nullptr);
}

void Input::RefreshGamepads()
{
	int count                = 0;
	SDL_JoystickID* gamepads = ::SDL_GetGamepads(&count);
	std::set<SDL_JoystickID> connected(gamepads, gamepads ? gamepads + count : gamepads);
	if (gamepads)
	{
		::SDL_free(gamepads);
	}

	// Drop pads that were unplugged.
	for (auto it = m_openGamepads.begin(); it != m_openGamepads.end();)
	{
		if (connected.count(it->first))
		{
			++it;
			continue;
		}
		if (it->second == m_sdlGamepad)
		{
			DEBUG_WARNING("Gamepad '%s' disconnected", m_gamepadId);
			SetActiveGamepad(nullptr);
		}
		::SDL_CloseGamepad(it->second);
		it = m_openGamepads.erase(it);
	}

	// Open newly plugged pads - every connected pad stays open so any of them can take over below.
	for (SDL_JoystickID id : connected)
	{
		if (!m_openGamepads.count(id))
		{
			if (SDL_Gamepad* gamepad = ::SDL_OpenGamepad(id))
			{
				m_openGamepads[id] = gamepad;
				DEBUG_INFO("Gamepad '%s' connected", ::SDL_GetGamepadName(gamepad));
			}
		}
	}

	// Follow whichever pad the player last touched, so a phantom/virtual device (e.g. Windows' own "Xbox Gaming
	// Device") or a second controller sitting at SDL's index 0 can't swallow the real one. With nothing active
	// yet, fall back to the preferred index, then to any connected pad.
	for (auto& [id, gamepad] : m_openGamepads)
	{
		if (gamepad != m_sdlGamepad && HasGamepadActivity(gamepad))
		{
			SetActiveGamepad(gamepad);
			break;
		}
	}
	if (!m_sdlGamepad && !m_openGamepads.empty())
	{
		auto it = m_openGamepads.find(GetGamepadInstanceIdAtIndex(m_gamepadIndex));
		SetActiveGamepad(it != m_openGamepads.end() ? it->second : m_openGamepads.begin()->second);
	}
}

void Input::SetActiveGamepad(SDL_Gamepad* gamepad)
{
	if (gamepad == m_sdlGamepad)
	{
		return;
	}
	m_sdlGamepad = gamepad;
	m_gamepadId  = gamepad ? ::SDL_GetGamepadName(gamepad) : "";
	// The button snapshot belongs to the old pad - left alone, a button held on it as it was unplugged (or as
	// the player picked up another pad) reads as released on the new pad next frame, and most game actions
	// fire on release (isInputJustReleased). Starting from all-up means only real presses on the new pad count.
	m_currControllerButtons.clear();
	if (gamepad)
	{
		DEBUG_INFO("Active gamepad is now '%s'", m_gamepadId);
	}

	// Button hints: picture this pad's face buttons the right way, and stop showing pad buttons once the last pad
	// is gone (nothing could press them).
	GamepadFamily family = GamepadFamily::Lettered;
	if (gamepad)
	{
		switch (::SDL_GetGamepadType(gamepad))
		{
			case SDL_GAMEPAD_TYPE_PS3:
			case SDL_GAMEPAD_TYPE_PS4:
			case SDL_GAMEPAD_TYPE_PS5:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
			case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
				family = GamepadFamily::Positional;
				break;
			default:
				break;
		}
	}
	if (family != m_gamepadFamily)
	{
		m_gamepadFamily = family;
		BumpHintRevision();
	}
	if (!gamepad)
	{
		SetActiveDevice(InputDevice::KeyboardMouse);
	}
}

bool Input::HasGamepadActivity(SDL_Gamepad* gamepad)
{
	for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button)
	{
		if (::SDL_GetGamepadButton(gamepad, (SDL_GamepadButton)button))
		{
			return true;
		}
	}
	// Well past any sane deadzone, so resting-stick drift on an idle pad never steals focus.
	constexpr Sint16 kActivityThreshold = 16384;
	for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis)
	{
		if (std::abs((int)::SDL_GetGamepadAxis(gamepad, (SDL_GamepadAxis)axis)) > kActivityThreshold)
		{
			return true;
		}
	}
	return false;
}

bool Input::IsGamepadConnected() const
{
	return m_sdlGamepad != nullptr;
}

// ============================================================================
// PARSING HELPERS
// ============================================================================

Input::AxisComponent Input::ParseAxisComponent(const std::string& component)
{
	if (component == "positive")
	{
		return AxisComponent::Positive;
	}
	if (component == "negative")
	{
		return AxisComponent::Negative;
	}

	ASSERT_MSG(false, "Invalid axis component: '%s'", component);
	return AxisComponent::Positive;
}

Input::Axis2Component Input::ParseAxis2Component(const std::string& component)
{
	if (component == "up")
	{
		return Axis2Component::Up;
	}
	if (component == "down")
	{
		return Axis2Component::Down;
	}
	if (component == "left")
	{
		return Axis2Component::Left;
	}
	if (component == "right")
	{
		return Axis2Component::Right;
	}

	ASSERT_MSG(false, "Invalid axis2 component: '%s'", component);
	return Axis2Component::Up;
}

Input::Axis2Direction Input::ParseAxis2Direction(const std::string& direction)
{
	if (direction == "x")
	{
		return Axis2Direction::X;
	}
	if (direction == "y")
	{
		return Axis2Direction::Y;
	}

	ASSERT_MSG(false, "Invalid axis2 direction: '%s'", direction);
	return Axis2Direction::X;
}

Input::VariableBindingAxis Input::ParseVariableBindingAxis(const std::string& axis)
{
	if (axis == "positive")
	{
		return VariableBindingAxis::Positive;
	}
	if (axis == "negative")
	{
		return VariableBindingAxis::Negative;
	}
	if (axis == "negativeToPositive")
	{
		return VariableBindingAxis::NegativeToPositive;
	}
	if (axis == "positiveToNegative")
	{
		return VariableBindingAxis::PositiveToNegative;
	}

	ASSERT_MSG(false, "Invalid variable binding axis: '%s'", axis);
	return VariableBindingAxis::Positive;
}

Input::PointerButton Input::ParsePointerButton(const std::string& button)
{
	if (button == "primary")
	{
		return PointerButton::Primary;
	}
	if (button == "secondary")
	{
		return PointerButton::Secondary;
	}
	if (button == "middle")
	{
		return PointerButton::Middle;
	}

	ASSERT_MSG(false, "Invalid pointer button: '%s'", button);
	return PointerButton::Primary;
}

// ============================================================================
// DEADZONE APPLICATION
// ============================================================================

float Input::ApplyDeadzone(float value) const
{
	// Simple axial deadzone with rescaling
	if (std::abs(value) < m_deadzone)
	{
		return 0.0f;
	}

	// Rescale to maintain full range outside deadzone
	float sign     = (value > 0.0f) ? 1.0f : -1.0f;
	float absValue = std::abs(value);
	return sign * ((absValue - m_deadzone) / (1.0f - m_deadzone));
}

glm::vec2 Input::ApplyRadialDeadzone(glm::vec2 value) const
{
	// Radial deadzone - treats the stick as a circle
	float magnitude = glm::length(value);

	if (magnitude < m_deadzone)
	{
		return glm::vec2(0.0f, 0.0f);
	}

	// Rescale to maintain full range outside deadzone
	glm::vec2 direction   = value / magnitude;
	float scaledMagnitude = (magnitude - m_deadzone) / (1.0f - m_deadzone);
	scaledMagnitude       = std::min(scaledMagnitude, 1.0f);

	return direction * scaledMagnitude;
}

// ============================================================================
// RAW INPUT
// ============================================================================

bool Input::IsKeyDown(SDL_Scancode key)
{
	return key < (int)m_currKeyboardState.size() && m_currKeyboardState[key];
}

bool Input::IsKeyJustPressed(SDL_Scancode key)
{
	return key < (int)m_currKeyboardState.size() && m_currKeyboardState[key] && !m_prevKeyboardState[key];
}

bool Input::IsKeyJustReleased(SDL_Scancode key)
{
	return key < (int)m_currKeyboardState.size() && !m_currKeyboardState[key] && m_prevKeyboardState[key];
}

bool Input::IsControllerButtonDown(SDL_GamepadButton button)
{
	return m_view.keysAllowed && m_sdlGamepad && button >= 0 && button < SDL_GAMEPAD_BUTTON_COUNT &&
	       !m_ignoredControllerButtons[button] && ::SDL_GetGamepadButton(m_sdlGamepad, button);
}

bool Input::IsControllerButtonJustPressed(SDL_GamepadButton button)
{
	// SDL3 has no polling-based "just pressed" query (that's event-driven, via SDL_EVENT_GAMEPAD_BUTTON_DOWN);
	// approximate it the same way keyboard edge detection works, off the same per-frame Update() snapshot.
	return IsControllerButtonDown(button) && !WasControllerButtonDownLastFrame(button);
}

bool Input::IsControllerButtonJustReleased(SDL_GamepadButton button)
{
	return !IsControllerButtonDown(button) && WasControllerButtonDownLastFrame(button);
}

bool Input::WasControllerButtonDownLastFrame(SDL_GamepadButton button)
{
	auto it = m_prevControllerButtons.find(button);
	return it != m_prevControllerButtons.end() && it->second;
}

glm::vec2 Input::GetPointerPosition() const
{
	if (!m_view.pointerAllowed)
	{
		return glm::vec2(-1.0f, -1.0f);
	}
	if (m_view.size.x <= 0.0f || m_view.size.y <= 0.0f)
	{
		return m_pointerPosition;
	}
	return (m_pointerPosition - m_view.origin) * m_view.gameSize / m_view.size;
}

bool Input::IsPointerButtonDown(PointerButton button)
{
	return m_currPointerButtons[(size_t)button];
}

bool Input::IsPointerButtonJustPressed(PointerButton button)
{
	return m_currPointerButtons[(size_t)button] && !m_prevPointerButtons[(size_t)button];
}

bool Input::IsPointerButtonJustReleased(PointerButton button)
{
	return !m_currPointerButtons[(size_t)button] && m_prevPointerButtons[(size_t)button];
}

void Input::HandleEvent(const SDL_Event& event)
{
	// Only the first finger to touch down is tracked - see m_hasActiveTouch's own comment. A second
	// simultaneous finger is simply ignored (real multi-touch is out of scope, see the pointer design's own
	// explicit non-goals) rather than fighting the first for control of the pointer.
	switch (event.type)
	{
		case SDL_EVENT_TEXT_INPUT:
			if (m_textInputActive && m_view.keysAllowed && event.text.text != nullptr)
			{
				m_typedText += event.text.text;
			}
			break;
		case SDL_EVENT_FINGER_DOWN:
			if (!m_hasActiveTouch)
			{
				m_hasActiveTouch = true;
				m_activeTouchId  = event.tfinger.fingerID;
			}
			if (event.tfinger.fingerID == m_activeTouchId)
			{
				m_pointerPosition         = glm::vec2(event.tfinger.x * (float)m_windowWidth, event.tfinger.y * (float)m_windowHeight);
				m_touchDown               = true;
				m_touchPressedSinceUpdate = true;
			}
			break;
		case SDL_EVENT_FINGER_MOTION:
			if (m_hasActiveTouch && event.tfinger.fingerID == m_activeTouchId)
			{
				m_pointerPosition = glm::vec2(event.tfinger.x * (float)m_windowWidth, event.tfinger.y * (float)m_windowHeight);
			}
			break;
		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED:
			if (m_hasActiveTouch && event.tfinger.fingerID == m_activeTouchId)
			{
				m_pointerPosition          = glm::vec2(event.tfinger.x * (float)m_windowWidth, event.tfinger.y * (float)m_windowHeight);
				m_hasActiveTouch           = false;
				m_touchDown                = false;
				m_touchReleasedSinceUpdate = true;
			}
			break;
		default:
			break;
	}
}

float Input::GetControllerAxisValue(SDL_GamepadAxis code)
{
	if (!m_sdlGamepad || !m_view.keysAllowed)
	{
		return 0.0f;
	}
	float rawValue = ::SDL_GetGamepadAxis(m_sdlGamepad, code) / 32767.0f;
	return ApplyDeadzone(rawValue);
}

// FIXED: Added break statements
float Input::GetControllerVariableValue(SDL_GamepadAxis code, VariableBindingAxis variableBindingAxis)
{
	float rawValue = GetControllerAxisValue(code);

	switch (variableBindingAxis)
	{
		case VariableBindingAxis::Positive:
			if (rawValue > 0.0f)
			{
				return rawValue;
			}
			break;

		case VariableBindingAxis::Negative:
			if (rawValue < 0.0f)
			{
				return -rawValue;
			}
			break;

		case VariableBindingAxis::NegativeToPositive:
			return (rawValue + 1.0f) / 2.0f;

		case VariableBindingAxis::PositiveToNegative:
			return (1.0f - rawValue) / 2.0f;
	}

	return 0.0f;
}

// ============================================================================
// STRING-BASED RAW INPUT
// ============================================================================

bool Input::IsStringKeyDown(const std::string& input)
{
	SDL_Scancode key = InputMaps::GetKeycodeFromString(input);
	return IsKeyDown(key);
}

bool Input::IsStringKeyJustPressed(const std::string& input)
{
	SDL_Scancode key = InputMaps::GetKeycodeFromString(input);
	return IsKeyJustPressed(key);
}

bool Input::IsStringKeyJustReleased(const std::string& input)
{
	SDL_Scancode key = InputMaps::GetKeycodeFromString(input);
	return IsKeyJustReleased(key);
}

bool Input::IsStringControllerButtonDown(const std::string& input)
{
	SDL_GamepadButton button = InputMaps::GetControllerButtonFromString(input);
	return IsControllerButtonDown(button);
}

bool Input::IsStringControllerButtonJustPressed(const std::string& input)
{
	SDL_GamepadButton button = InputMaps::GetControllerButtonFromString(input);
	return IsControllerButtonJustPressed(button);
}

bool Input::IsStringControllerButtonJustReleased(const std::string& input)
{
	SDL_GamepadButton button = InputMaps::GetControllerButtonFromString(input);
	return IsControllerButtonJustReleased(button);
}

float Input::GetStringControllerAxisValue(const std::string& input)
{
	SDL_GamepadAxis axis = InputMaps::GetControllerAxisFromString(input);
	return GetControllerAxisValue(axis);
}

// ============================================================================
// BINDING CREATION
// ============================================================================

void Input::CreateButtonBinding(const std::string& input, SDL_Scancode code)
{
	m_buttonBindings[input].keycodes.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::Key, (int)code, InputComponent::None});
}

void Input::CreateButtonBinding(const std::string& input, SDL_GamepadButton code)
{
	m_buttonBindings[input].controllerButtons.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadButton, (int)code, InputComponent::None});
}

void Input::CreateButtonBinding(const std::string& input, PointerButton code)
{
	m_buttonBindings[input].pointerButtons.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::PointerButton, (int)code, InputComponent::None});
}

void Input::CreateVariableBinding(const std::string& input, SDL_Scancode code)
{
	m_variableBindings[input].buttonBindings.keycodes.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::Key, (int)code, InputComponent::None});
}

void Input::CreateVariableBinding(const std::string& input, SDL_GamepadButton code)
{
	m_variableBindings[input].buttonBindings.controllerButtons.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadButton, (int)code, InputComponent::None});
}

void Input::CreateVariableBinding(const std::string& input, SDL_GamepadAxis code,
                                  VariableBindingAxis variableBindingAxis)
{
	m_variableBindings[input].controllerVariables.insert({variableBindingAxis, code});
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadAxis, (int)code, InputComponent::None});
}

void Input::CreateAxisBinding(const std::string& input, SDL_Scancode code, AxisComponent axis)
{
	AddDisplaySource(input, InputSource{InputSourceKind::Key, (int)code,
	                                    axis == AxisComponent::Positive ? InputComponent::Positive : InputComponent::Negative});
	switch (axis)
	{
		case AxisComponent::Positive:
			m_axisBindings[input].positive.keycodes.insert(code);
			break;
		case AxisComponent::Negative:
			m_axisBindings[input].negative.keycodes.insert(code);
			break;
		default:
			ASSERT(false);
	}
}

void Input::CreateAxisBinding(const std::string& input, SDL_GamepadButton code, AxisComponent axis)
{
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadButton, (int)code,
	                                    axis == AxisComponent::Positive ? InputComponent::Positive : InputComponent::Negative});
	switch (axis)
	{
		case AxisComponent::Positive:
			m_axisBindings[input].positive.controllerButtons.insert(code);
			break;
		case AxisComponent::Negative:
			m_axisBindings[input].negative.controllerButtons.insert(code);
			break;
		default:
			ASSERT(false);
	}
}

void Input::CreateAxisBinding(const std::string& input, SDL_GamepadAxis code)
{
	m_axisBindings[input].controllerAxis.insert(code);
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadAxis, (int)code, InputComponent::None});
}

void Input::CreateAxis2Binding(const std::string& input, SDL_Scancode code, Axis2Component axis)
{
	AddDisplaySource(input, InputSource{InputSourceKind::Key, (int)code, ToInputComponent(axis)});
	switch (axis)
	{
		case Axis2Component::Up:
			m_axis2Bindings[input].yAxis.positive.keycodes.insert(code);
			break;
		case Axis2Component::Down:
			m_axis2Bindings[input].yAxis.negative.keycodes.insert(code);
			break;
		case Axis2Component::Left:
			m_axis2Bindings[input].xAxis.negative.keycodes.insert(code);
			break;
		case Axis2Component::Right:
			m_axis2Bindings[input].xAxis.positive.keycodes.insert(code);
			break;
		default:
			ASSERT(false);
	}
}

void Input::CreateAxis2Binding(const std::string& input, SDL_GamepadButton code, Axis2Component axis)
{
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadButton, (int)code, ToInputComponent(axis)});
	switch (axis)
	{
		case Axis2Component::Up:
			m_axis2Bindings[input].yAxis.positive.controllerButtons.insert(code);
			break;
		case Axis2Component::Down:
			m_axis2Bindings[input].yAxis.negative.controllerButtons.insert(code);
			break;
		case Axis2Component::Left:
			m_axis2Bindings[input].xAxis.negative.controllerButtons.insert(code);
			break;
		case Axis2Component::Right:
			m_axis2Bindings[input].xAxis.positive.controllerButtons.insert(code);
			break;
		default:
			ASSERT(false);
	}
}

void Input::CreateAxis2Binding(const std::string& input, SDL_GamepadAxis code, Axis2Direction axis)
{
	AddDisplaySource(input, InputSource{InputSourceKind::GamepadAxis, (int)code,
	                                    axis == Axis2Direction::X ? InputComponent::X : InputComponent::Y});
	switch (axis)
	{
		case Axis2Direction::X:
			m_axis2Bindings[input].xAxis.controllerAxis.insert(code);
			break;
		case Axis2Direction::Y:
			// Axis2's Y is up-positive (Axis2Component::Up -> yAxis.positive), but SDL's stick Y axes report up as
			// negative - invert so a stick pushed up reads the same as the Up keys/D-pad rather than the opposite.
			m_axis2Bindings[input].yAxis.invertedControllerAxis.insert(code);
			break;
		default:
			ASSERT(false);
	}
}

// ============================================================================
// HIGH-LEVEL BUTTON INPUT
// ============================================================================

bool Input::CheckBinding(const std::string& input, bool (Input::*keyCheck)(SDL_Scancode),
                         bool (Input::*buttonCheck)(SDL_GamepadButton), bool (Input::*pointerCheck)(PointerButton))
{
	auto it = m_buttonBindings.find(input);
	if (it == m_buttonBindings.end())
	{
		WarnMissingBindingOnce(input);
		return false;
	}

	// Check keyboard inputs (not while text entry owns the keyboard - see StartTextInput)
	for (auto keycode : KeyboardBindings(it->second.keycodes))
	{
		if ((this->*keyCheck)(keycode))
		{
			return true;
		}
	}

	// Check controller button inputs
	for (auto controllerButton : it->second.controllerButtons)
	{
		if ((this->*buttonCheck)(controllerButton))
		{
			return true;
		}
	}

	// Check pointer (mouse/touch) button inputs - see PointerButton's own comment.
	for (auto pointerButton : it->second.pointerButtons)
	{
		if ((this->*pointerCheck)(pointerButton))
		{
			return true;
		}
	}

	return false;
}

bool Input::IsInputDown(const std::string& input)
{
	return CheckBinding(input, &Input::IsKeyDown, &Input::IsControllerButtonDown, &Input::IsPointerButtonDown);
}

bool Input::IsInputJustPressed(const std::string& input)
{
	return CheckBinding(input, &Input::IsKeyJustPressed, &Input::IsControllerButtonJustPressed,
	                    &Input::IsPointerButtonJustPressed);
}

bool Input::IsInputJustReleased(const std::string& input)
{
	return CheckBinding(input, &Input::IsKeyJustReleased, &Input::IsControllerButtonJustReleased,
	                    &Input::IsPointerButtonJustReleased);
}

// ============================================================================
// AXIS CALCULATION HELPER
// ============================================================================

float Input::CalculateAxisValue(const AxisBinding& binding)
{
	float positive = 0.0f;

	// Check positive keyboard inputs (not while text entry owns the keyboard)
	for (auto keycode : KeyboardBindings(binding.positive.keycodes))
	{
		if (IsKeyDown(keycode))
		{
			positive = 1.0f;
			break;
		}
	}

	// Check positive controller button inputs
	if (positive == 0.0f)
	{
		for (auto controllerButton : binding.positive.controllerButtons)
		{
			if (IsControllerButtonDown(controllerButton))
			{
				positive = 1.0f;
				break;
			}
		}
	}

	float negative = 0.0f;

	// Check negative keyboard inputs (not while text entry owns the keyboard)
	for (auto keycode : KeyboardBindings(binding.negative.keycodes))
	{
		if (IsKeyDown(keycode))
		{
			negative = 1.0f;
			break;
		}
	}

	// Check negative controller button inputs
	if (negative == 0.0f)
	{
		for (auto controllerButton : binding.negative.controllerButtons)
		{
			if (IsControllerButtonDown(controllerButton))
			{
				negative = 1.0f;
				break;
			}
		}
	}

	float value = positive - negative;

	// Add analog stick contribution
	for (auto controllerAxis : binding.controllerAxis)
	{
		value += GetControllerAxisValue(controllerAxis);
	}
	for (auto controllerAxis : binding.invertedControllerAxis)
	{
		value -= GetControllerAxisValue(controllerAxis);
	}

	// Clamp between -1 and 1
	return std::clamp(value, -1.0f, 1.0f);
}

// ============================================================================
// HIGH-LEVEL AXIS/VARIABLE INPUT
// ============================================================================

void Input::WarnMissingBindingOnce(const std::string& input)
{
	// insert() returns {iterator, false} if already present - only logs the first time a given name is queried
	// and found missing, so a binding that's genuinely absent (polled every frame, e.g. UIDir/UIAccept before
	// this whole safe-default fix existed) doesn't flood the log every single frame.
	if (m_warnedMissingBindings.insert(input).second)
	{
		DEBUG_ERROR("Input binding '%s' not found - returning a safe default instead of asserting", input);
	}
}

float Input::GetInputVariable(const std::string& input)
{
	auto it = m_variableBindings.find(input);
	if (it == m_variableBindings.end())
	{
		WarnMissingBindingOnce(input);
		return 0.0f;
	}

	float value = 0.0f;

	// Check button bindings (keyboard - not while text entry owns the keyboard)
	for (auto keycode : KeyboardBindings(it->second.buttonBindings.keycodes))
	{
		if (IsKeyDown(keycode))
		{
			value = 1.0f;
			break;
		}
	}

	// Check button bindings (controller)
	if (value == 0.0f)
	{
		for (auto controllerButton : it->second.buttonBindings.controllerButtons)
		{
			if (IsControllerButtonDown(controllerButton))
			{
				value = 1.0f;
				break;
			}
		}
	}

	// Add controller variable contributions
	for (const auto& controllerVar : it->second.controllerVariables)
	{
		value += GetControllerVariableValue(controllerVar.controllerAxis, controllerVar.variableBindingAxis);
	}

	// Clamp to [0, 1]
	return std::clamp(value, 0.0f, 1.0f);
}

float Input::GetInputAxis(const std::string& input)
{
	auto it = m_axisBindings.find(input);
	if (it == m_axisBindings.end())
	{
		WarnMissingBindingOnce(input);
		return 0.0f;
	}

	return CalculateAxisValue(it->second);
}

glm::vec2 Input::GetInputAxis2(const std::string& input)
{
	auto it = m_axis2Bindings.find(input);
	if (it == m_axis2Bindings.end())
	{
		WarnMissingBindingOnce(input);
		return glm::vec2(0.0f, 0.0f);
	}

	float xAxis = CalculateAxisValue(it->second.xAxis);
	float yAxis = CalculateAxisValue(it->second.yAxis);

	return ApplyRadialDeadzone(glm::vec2{xAxis, yAxis});
}

}  // namespace Struktur::Input

// ============================================================================
// TEXT ENTRY
// ============================================================================

const std::set<SDL_Scancode>& Struktur::Input::Input::KeyboardBindings(const std::set<SDL_Scancode>& keycodes) const
{
	static const std::set<SDL_Scancode> NO_KEYS;
	return m_textInputActive ? NO_KEYS : keycodes;
}

void Struktur::Input::Input::StartTextInput(SDL_Window* window)
{
	m_typedText.clear();
	m_textInputActive = true;
	if (window != nullptr && !::SDL_StartTextInput(window))
	{
		DEBUG_WARNING("SDL_StartTextInput failed: %s", ::SDL_GetError());
	}
}

void Struktur::Input::Input::StopTextInput(SDL_Window* window)
{
	if (!m_textInputActive)
	{
		return;
	}
	m_textInputActive = false;
	m_typedText.clear();
	if (window != nullptr)
	{
		::SDL_StopTextInput(window);
	}
}

bool Struktur::Input::Input::IsTextInputActive() const
{
	return m_textInputActive;
}

std::string Struktur::Input::Input::TakeTypedText()
{
	return std::exchange(m_typedText, std::string());
}

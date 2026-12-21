#include "SettingsWindow.h"

#include "Debug/Editor/Editor.h"
#include "Debug/Editor/EditorTheme.h"
#include "Engine/Core/EngineSettings.h"
#include "Engine/GameContext.h"
#include "Engine/Renderer/GraphicsDevice.h"

namespace Struktur::Debug
{
// Helper function for tooltips
static void HelpMarker(const char* desc)
{
	ImGui::TextDisabled("(?)");
	if (ImGui::IsItemHovered())
	{
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
		ImGui::TextUnformatted(desc);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

void SettingsWindow::Render(GameContext& context)
{
	if (!m_isVisible)
	{
		return;
	}

	if (!ImGui::Begin(m_name.c_str(), &m_isOpen))
	{
		// Collapsed or a hidden tab: nothing in it is drawn, so nothing is worked out for it.
		ImGui::End();
		return;
	}

	ImGui::Text("Configure editor behavior and debug visualization");
	ImGui::Separator();

	// Use tabs for different setting categories
	if (ImGui::BeginTabBar("SettingsTabs"))
	{
		if (ImGui::BeginTabItem("Debug Rendering"))
		{
			RenderDebugRenderSettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Viewport"))
		{
			RenderViewportSettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Hierarchy"))
		{
			RenderHierarchySettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Inspector"))
		{
			RenderInspectorSettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Grid"))
		{
			RenderGridSettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Performance"))
		{
			RenderPerformanceSettings(context);
			ImGui::EndTabItem();
		}

		if (ImGui::BeginTabItem("Theme"))
		{
			RenderThemeSettings(context);
			ImGui::EndTabItem();
		}

		ImGui::EndTabBar();
	}

	ImGui::Separator();

	// Global actions
	if (ImGui::Button("Save Settings"))
	{
		context.GetEditor().GetSettings().SaveToFile("editor_settings.json");
	}
	ImGui::SameLine();
	if (ImGui::Button("Load Settings"))
	{
		context.GetEditor().GetSettings().LoadFromFile("editor_settings.json");
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset to Defaults"))
	{
		// Reset all settings to defaults
		context.GetEditor().GetSettings() = EditorSettings();
	}

	ImGui::End();
}

void SettingsWindow::RenderDebugRenderSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().debugRender;

	ImGui::SeparatorText("In-Game Debug Visualization");

	ImGui::Spacing();
	ImGui::SeparatorText("Physics Debug Rendering");

	if (ImGui::Checkbox("Show Physics Shapes", &settings.showPhysicsShapes))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw collision shape outlines");

	if (ImGui::Checkbox("Show Physics Bodies", &settings.showPhysicsBodies))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw rigid body information");

	if (ImGui::Checkbox("Show Physics Joints", &settings.showPhysicsJoints))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw joint connections");

	if (ImGui::Checkbox("Show Physics AABBs", &settings.showPhysicsAABBs))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw axis-aligned bounding boxes");

	if (ImGui::Checkbox("Show Contact Points", &settings.showPhysicsContactPoints))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw collision contact points");

	if (ImGui::SliderFloat("Physics Alpha", &settings.physicsShapeAlpha, 0.0f, 1.0f))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}

	ImGui::Spacing();
	ImGui::SeparatorText("Level & Entity Visualization");

	if (ImGui::Checkbox("Show Level Boundaries", &settings.showLevelBounds))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}

	if (ImGui::SliderFloat("Level Bounds Thickness", &settings.levelBoundsThickness, 1.0f, 5.0f))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}

	if (ImGui::Checkbox("Show Entity Gizmos", &settings.showEntityGizmos))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Show transform handles and icons");

	if (ImGui::Checkbox("Show Selected Entity Highlight", &settings.showSelectedEntityHighlight))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
	ImGui::SameLine();
	HelpMarker("Draw a ring around the entity selected in the Hierarchy/Inspector");

	if (ImGui::SliderFloat("Selection Highlight Radius", &settings.selectedEntityHighlightRadius, 4.0f, 64.0f))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}

	if (ImGui::Checkbox("Show Grid", &settings.showGrid))
	{
		context.GetEditor().GetSettings().NotifySettingChanged("debugRender");
	}
}

void SettingsWindow::RenderViewportSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().viewport;

	ImGui::SeparatorText("Viewport Display");

	ImGui::Checkbox("Show Statistics", &settings.showStats);

	ImGui::Checkbox("Lock Aspect Ratio", &settings.lockAspectRatio);

	if (settings.lockAspectRatio)
	{
		ImGui::SliderFloat("Target Aspect Ratio", &settings.targetAspectRatio, 1.0f, 3.0f, "%.2f");

		// Preset buttons
		if (ImGui::Button("16:9"))
		{
			settings.targetAspectRatio = 16.0f / 9.0f;
		}
		ImGui::SameLine();
		if (ImGui::Button("16:10"))
		{
			settings.targetAspectRatio = 16.0f / 10.0f;
		}
		ImGui::SameLine();
		if (ImGui::Button("4:3"))
		{
			settings.targetAspectRatio = 4.0f / 3.0f;
		}
		ImGui::SameLine();
		if (ImGui::Button("21:9"))
		{
			settings.targetAspectRatio = 21.0f / 9.0f;
		}
	}
}

void SettingsWindow::RenderHierarchySettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().hierarchy;

	ImGui::SeparatorText("Display Options");

	ImGui::Checkbox("Show Entity IDs", &settings.showEntityIDs);
	ImGui::SameLine();
	HelpMarker("Display entity ID numbers in hierarchy");

	ImGui::Checkbox("Auto Expand New Entities", &settings.autoExpandNew);

	ImGui::Checkbox("Sort Alphabetically", &settings.sortAlphabetically);
}

void SettingsWindow::RenderInspectorSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().inspector;

	ImGui::SeparatorText("Inspector Behavior");

	ImGui::Checkbox("Show Advanced Properties", &settings.showAdvancedProperties);

	ImGui::Checkbox("Auto Expand Components", &settings.autoExpandComponents);

	ImGui::SliderFloat("Drag Speed", &settings.dragSpeed, 0.01f, 1.0f);
	ImGui::SameLine();
	HelpMarker("Speed of dragging float/int values");
}

void SettingsWindow::RenderGridSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().grid;

	ImGui::SeparatorText("Grid Display");

	ImGui::DragFloat("Grid Size", &settings.gridSize, 1.0f, 8.0f, 256.0f);

	ImGui::SliderFloat("Grid Opacity", &settings.gridOpacity, 0.0f, 1.0f);

	ImGui::Checkbox("Snap to Grid", &settings.snapToGrid);
	ImGui::SameLine();
	HelpMarker("Snap entity positions to grid when moving");
}

void SettingsWindow::RenderPerformanceSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().performance;

	ImGui::SeparatorText("Rendering");

	// VSync/target-FPS live on GameData (the live, in-memory mirror of Core::EngineSettings - shared with the
	// non-editor desktop loop, not an editor-only concept) rather than EditorSettings::PerformanceSettings, so
	// this window is just a view onto them. Saved immediately on change so the choice survives the next launch.
	Core::GameData& gameData = context.GetGameData();

	if (ImGui::Checkbox("VSync", &gameData.vsyncEnabled))
	{
		context.GetGraphicsDevice().SetVSync(gameData.vsyncEnabled);
		Core::EngineSettings::Save({gameData.vsyncEnabled, gameData.targetFps});
	}
	ImGui::SameLine();
	HelpMarker("Sync frame presentation to the display's refresh rate. Eliminates tearing.");

	bool uncapped = gameData.targetFps <= 0;
	if (ImGui::Checkbox("Uncapped", &uncapped))
	{
		gameData.targetFps = uncapped ? 0 : 60;
		Core::EngineSettings::Save({gameData.vsyncEnabled, gameData.targetFps});
	}

	ImGui::BeginDisabled(uncapped);
	int targetFps = gameData.targetFps > 0 ? gameData.targetFps : 60;
	if (ImGui::DragInt("Target FPS", &targetFps, 1.0f, 1, 1000))
	{
		gameData.targetFps = targetFps;
		Core::EngineSettings::Save({gameData.vsyncEnabled, gameData.targetFps});
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	HelpMarker("Caps the desktop loop to this framerate independent of VSync - useful to reduce power draw/"
	           "latency below the display's refresh rate.");

	ImGui::Spacing();
	ImGui::SeparatorText("Monitoring");

	ImGui::Checkbox("Show Performance Metrics", &settings.showPerformanceMetrics);

	if (settings.showPerformanceMetrics)
	{
		ImGui::Spacing();
		// Own TimeSystem instead of a raylib-style GetFPS()/GetFrameTime(), same as DebugInfoWindow's
		// equivalent readout.
		Core::TimeSystem& timeSystem = context.GetTimeSystem();
		ImGui::Text("Current FPS: %.0f", timeSystem.unscaledDelta > 0.0f ? 1.0f / timeSystem.unscaledDelta : 0.0f);
		ImGui::Text("Frame Time: %.3f ms", timeSystem.unscaledDelta * 1000.0f);
	}
}

void SettingsWindow::RenderThemeSettings(GameContext& context)
{
	auto& settings = context.GetEditor().GetSettings().theme;

	ImGui::SeparatorText("Editor Theme");

	const char* themes[] = {"Dark", "Light", "Classic"};

	if (ImGui::Combo("Theme", &settings.currentTheme, themes, IM_ARRAYSIZE(themes)))
	{
		// Apply theme immediately
		switch (settings.currentTheme)
		{
			case 0:
				EditorTheme::ApplyDarkTheme();
				break;
			case 1:
				EditorTheme::ApplyLightTheme();
				break;
			case 2:
				EditorTheme::ApplyClassicTheme();
				break;
		}
	}

	ImGui::Spacing();

	// Quick preview
	ImGui::Text("Preview:");
	ImGui::Button("Button");
	ImGui::SameLine();
	static bool previewCheck = false;
	ImGui::Checkbox("Checkbox", &previewCheck);

	float value = 0.5f;
	ImGui::SliderFloat("Slider", &value, 0.0f, 1.0f);
}
}  // namespace Struktur::Debug

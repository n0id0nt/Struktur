#include "DeviceSimulatorWindow.h"

#include <imgui.h>

#include <optional>

#include "Engine/Fitness/Ble/SimulatedBleCentral.h"
#include "Engine/Fitness/FitnessManager.h"
#include "Engine/GameContext.h"

namespace Struktur::Debug
{
static const char* const MODE_NAMES[] = {"Rider", "Constant", "Noisy"};

DeviceSimulatorWindow::DeviceSimulatorWindow()
    : EditorWindow("Device Simulator")
{
}

void DeviceSimulatorWindow::Render(GameContext& context)
{
	if (!ImGui::Begin(m_name.c_str(), &m_isOpen))
	{
		ImGui::End();
		return;
	}

	Fitness::SimulatedBleCentral* central =
	    dynamic_cast<Fitness::SimulatedBleCentral*>(&context.GetFitnessManager().GetCentral());
	if (central == nullptr)
	{
		ImGui::TextWrapped("The game is using real Bluetooth devices. Start it with --demo, or with "
		                   "STRUKTUR_FITNESS_SIMULATE=1 set, to simulate a trainer, heart rate monitor and power "
		                   "meter here.");
		ImGui::End();
		return;
	}

	ImGui::TextDisabled("Rider: the synthetic rider. Constant: the value. Noisy: the value with random noise.");
	if (ImGui::Button("All to Rider"))
	{
		for (int i = 0; i < (int)Fitness::SimulatedChannel::COUNT; ++i)
		{
			central->GetOutput((Fitness::SimulatedChannel)i).mode = Fitness::SimulatedOutputMode::RIDER;
		}
	}

	if (ImGui::CollapsingHeader("Smart Trainer", ImGuiTreeNodeFlags_DefaultOpen))
	{
		RenderTrainer(*central);
		RenderChannel(*central, Fitness::SimulatedChannel::TRAINER_POWER, "W", 2000.0);
		RenderChannel(*central, Fitness::SimulatedChannel::TRAINER_CADENCE, "rpm", 200.0);
	}
	if (ImGui::CollapsingHeader("Heart Rate Monitor", ImGuiTreeNodeFlags_DefaultOpen))
	{
		RenderChannel(*central, Fitness::SimulatedChannel::HEART_RATE, "bpm", 255.0);
	}
	if (ImGui::CollapsingHeader("Power Meter", ImGuiTreeNodeFlags_DefaultOpen))
	{
		RenderChannel(*central, Fitness::SimulatedChannel::POWER_METER_POWER, "W", 2000.0);
		RenderChannel(*central, Fitness::SimulatedChannel::POWER_METER_CADENCE, "rpm", 200.0);
	}

	ImGui::End();
}

// What the game has asked the trainer for.
void DeviceSimulatorWindow::RenderTrainer(Fitness::SimulatedBleCentral& central)
{
	const Fitness::FakeFtmsTrainer& trainer = central.GetTrainer();
	const std::optional<int> targetPower    = trainer.GetTargetPower();
	const std::optional<double> targetGrade = trainer.GetTargetGradePercent();
	if (!trainer.HasControl())
	{
		ImGui::TextDisabled("Not controlled by the game");
	}
	else if (targetPower)
	{
		ImGui::Text("ERG target: %d W", *targetPower);
	}
	else if (targetGrade)
	{
		ImGui::Text("Simulation grade: %.1f %%", *targetGrade);
	}
	else
	{
		ImGui::TextDisabled("Controlled, no target set");
	}
}

void DeviceSimulatorWindow::RenderChannel(Fitness::SimulatedBleCentral& central, Fitness::SimulatedChannel channel,
                                          const char* units, double maxValue)
{
	Fitness::SimulatedOutput& output = central.GetOutput(channel);
	ImGui::PushID((int)channel);
	ImGui::SeparatorText(Fitness::SimulatedBleCentral::GetChannelName(channel));

	int mode = (int)output.mode;
	ImGui::SetNextItemWidth(110.0f);
	if (ImGui::Combo("##mode", &mode, MODE_NAMES, IM_ARRAYSIZE(MODE_NAMES)))
	{
		output.mode = (Fitness::SimulatedOutputMode)mode;
	}
	ImGui::SameLine();
	ImGui::Text("Sending %.0f %s", central.GetSentValue(channel), units);

	if (output.mode != Fitness::SimulatedOutputMode::RIDER)
	{
		const double minValue = 0.0;
		ImGui::SetNextItemWidth(160.0f);
		ImGui::DragScalar("Value", ImGuiDataType_Double, &output.value, 1.0f, &minValue, &maxValue, "%.0f");
	}
	if (output.mode == Fitness::SimulatedOutputMode::NOISY)
	{
		const double minNoise = 0.0;
		ImGui::SetNextItemWidth(160.0f);
		ImGui::DragScalar("Noise (std dev)", ImGuiDataType_Double, &output.noise, 0.1f, &minNoise, &maxValue,
		                  "%.1f");
	}
	ImGui::PopID();
}
}  // namespace Struktur::Debug

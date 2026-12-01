#pragma once

#include "EditorWindow.h"

namespace Struktur
{
namespace Fitness
{
class SimulatedBleCentral;
enum class SimulatedChannel;
}  // namespace Fitness

namespace Debug
{
// Drives the simulated smart trainer, heart rate monitor and power meter (Fitness::SimulatedBleCentral): each value
// they send follows the synthetic rider, holds a constant, or holds a constant with random noise. Only works when the
// game runs on simulated devices (--demo or STRUKTUR_FITNESS_SIMULATE=1).
class DeviceSimulatorWindow : public EditorWindow
{
public:
	DeviceSimulatorWindow();

	void Render(GameContext& context) override;

private:
	void RenderTrainer(Fitness::SimulatedBleCentral& central);
	void RenderChannel(Fitness::SimulatedBleCentral& central, Fitness::SimulatedChannel channel, const char* units,
	                   double maxValue);
};
}  // namespace Debug
}  // namespace Struktur

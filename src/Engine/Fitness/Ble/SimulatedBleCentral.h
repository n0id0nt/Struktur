#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <random>

#include "Engine/Fitness/Ble/FakeBleCentral.h"
#include "Engine/Fitness/Ble/FakeDevices.h"

namespace Struktur::Fitness
{
// One value a simulated device sends.
enum class SimulatedChannel
{
	TRAINER_POWER,
	TRAINER_CADENCE,
	HEART_RATE,
	POWER_METER_POWER,
	POWER_METER_CADENCE,
	COUNT
};

// Where a channel's value comes from: the synthetic rider, a fixed value, or a fixed value with random noise.
enum class SimulatedOutputMode
{
	RIDER,
	CONSTANT,
	NOISY
};

struct SimulatedOutput
{
	SimulatedOutputMode mode = SimulatedOutputMode::RIDER;
	double value             = 0.0;
	// NOISY: the standard deviation of the noise added to value, in the channel's own units.
	double noise = 0.0;
};

// A self-running FakeBleCentral with a fake FTMS trainer, heart rate strap and power meter that advertise while a
// scan is running and stream data on their own. A synthetic rider drives them: in ERG the rider's power follows the
// trainer's target with a ~1 s lag and a little noise; in simulation it rises and falls with the grade around a steady
// effort; cadence sags on climbs; heart rate drifts towards a level set by power over ~25 s. Each channel can instead
// send a constant value, or a constant value with noise (GetOutput).
// For working on the fitness screens with no hardware: the game uses it with --demo or STRUKTUR_FITNESS_SIMULATE=1
// (see GameContext). Single-threaded like its base - all work happens in Poll(), which FitnessManager calls from the
// game thread every frame.
class SimulatedBleCentral : public FakeBleCentral
{
public:
	SimulatedBleCentral();

	void Poll() override;

	// Overrides for each channel (the editor's Device Simulator sets them). RIDER, the default, keeps the synthetic
	// rider.
	SimulatedOutput& GetOutput(SimulatedChannel channel);
	// The value last sent on a channel.
	double GetSentValue(SimulatedChannel channel) const;
	const FakeFtmsTrainer& GetTrainer() const;

	static const char* GetChannelName(SimulatedChannel channel);

private:
	double SecondsSinceStart() const;
	void StepRider(double now, double deltaSeconds);
	void StepCrank(double now, double deltaSeconds);
	// The channel's value for this data tick: the rider's, or its override.
	double ResolveOutput(SimulatedChannel channel, double riderValue);

	std::chrono::steady_clock::time_point m_start;
	std::unique_ptr<FakeFtmsTrainer> m_trainer;
	BleAddress m_heartRateAddress;
	BleAddress m_powerMeterAddress;
	double m_nextAdvertiseSeconds;
	double m_nextDataSeconds;
	uint16_t m_crankRevolutions;
	uint16_t m_crankEventTime;
	double m_lastRiderSeconds;
	double m_riderPower;
	double m_riderCadence;
	double m_riderHeartRate;
	double m_crankAccumulator;
	std::array<SimulatedOutput, (size_t)SimulatedChannel::COUNT> m_outputs;
	std::array<double, (size_t)SimulatedChannel::COUNT> m_sentValues;
	std::mt19937 m_random;
};
}  // namespace Struktur::Fitness

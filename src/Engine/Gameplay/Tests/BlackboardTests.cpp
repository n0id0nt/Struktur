#include <vector>

#include "Engine/Gameplay/Blackboard.h"
#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/Selector.h"
#include "doctest.h"

using namespace Struktur::Gameplay;
using Struktur::Jobs::JobSystem;
using Struktur::Jobs::JobSystemConfig;

// Stands in for state: how far along each actor is.
struct Position
{
	double metres = 0.0;
};

// How far behind the leader an actor is, and whether it has been dropped.
struct Gap
{
	double behind = 0.0;
	bool dropped  = false;
};
STRUKTUR_NET_KNOWLEDGE(Gap, BLACKBOARD)

struct Leader
{
	double metres = 0.0;
};

static bool FillGap(const Leader& leader, const entt::registry& registry, entt::entity entity, Gap& gap)
{
	gap.behind         = leader.metres - registry.get<Position>(entity).metres;
	const bool dropped = gap.behind > 100.0;
	const bool changed = dropped != gap.dropped;
	gap.dropped        = dropped;
	return changed;
}

// Enough actors for many chunks, spread out so that some are dropped.
struct Peloton
{
	entt::registry registry;
	std::vector<entt::entity> riders;

	Peloton()
	{
		for (size_t index = 0; index < 1000; ++index)
		{
			const entt::entity rider = registry.create();
			registry.emplace<Position>(rider, static_cast<double>(index % 250));
			registry.emplace<Gap>(rider);
			registry.emplace<BehaviourSelector>(rider);
			riders.push_back(rider);
		}
	}

	BlackboardChanges Update(int workers, double leaderMetres)
	{
		JobSystemConfig config;
		config.workerCount = workers;
		JobSystem jobs(config);
		BlackboardChanges changes;
		UpdateBlackboards(jobs, registry, Leader{leaderMetres}, &FillGap, changes, 7);
		return changes;
	}
};

TEST_CASE("Blackboard jobs give the same values inline and on workers")
{
	Peloton alone;
	Peloton shared;
	const BlackboardChanges aloneChanges  = alone.Update(0, 249.0);
	const BlackboardChanges sharedChanges = shared.Update(4, 249.0);

	CHECK(aloneChanges.GetActors() == sharedChanges.GetActors());
	CHECK(aloneChanges.GetActors().size() == 596);  // 149 of every 250 are more than 100 m back
	bool same = true;
	for (const entt::entity rider : alone.riders)
	{
		const Gap& first  = alone.registry.get<Gap>(rider);
		const Gap& second = shared.registry.get<Gap>(rider);
		same              = same && first.behind == second.behind && first.dropped == second.dropped;
	}
	CHECK(same);
}

TEST_CASE("Only an actor whose blackboard changed is reported, and marked by the main thread")
{
	Peloton peloton;
	peloton.Update(2, 249.0);
	// The same state again: nothing a selector reads has changed.
	CHECK(peloton.Update(2, 249.0).GetActors().empty());

	// One rider catches up.
	const entt::entity chaser                    = peloton.riders.front();
	peloton.registry.get<Position>(chaser).metres = 240.0;
	BlackboardChanges changes                    = peloton.Update(2, 249.0);
	REQUIRE(changes.GetActors().size() == 1);
	CHECK(changes.GetActors().front() == chaser);
	CHECK_FALSE(peloton.registry.all_of<SelectionNeeded>(chaser));

	CHECK(changes.Mark(peloton.registry) == 1);
	CHECK(peloton.registry.all_of<SelectionNeeded>(chaser));
	CHECK(peloton.registry.storage<SelectionNeeded>().size() == 1);
	CHECK(changes.GetActors().empty());
}

TEST_CASE("Marking skips an actor that has gone since its blackboard changed")
{
	Peloton peloton;
	BlackboardChanges changes = peloton.Update(0, 249.0);
	peloton.registry.destroy(peloton.riders.front());
	CHECK(changes.Mark(peloton.registry) == 596);
	CHECK(peloton.registry.storage<SelectionNeeded>().size() == 595);
}

TEST_CASE("Blackboard jobs with no blackboards do nothing")
{
	JobSystemConfig config;
	config.workerCount = 0;
	JobSystem jobs(config);
	entt::registry registry;
	BlackboardChanges changes;
	UpdateBlackboards(jobs, registry, Leader{}, &FillGap, changes);
	CHECK(changes.GetActors().empty());
}

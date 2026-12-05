#pragma once

// Blackboard jobs (docs/networking/adr/0015): what an actor's behaviour and selector need to know, worked out from
// state in chunks on the job system. A blackboard is local knowledge: built on each machine, never sent, and read the
// frame after it was built.
//
// A game runs UpdateBlackboards at the end of a frame, normally from a post-frame job (Jobs::FrameScheduler), so it is
// done at the next frame's sync point. A job may not add components, so the actors to ask again are collected in
// BlackboardChanges, and the main thread marks them before it runs the selectors.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Jobs/JobSystem.h"
#include "Engine/Net/Core/NetKnowledge.h"
#include "entt/entt.hpp"

namespace Struktur::Gameplay
{
// How many actors one job fills.
inline constexpr size_t BLACKBOARD_CHUNK = 64;

// Fills one actor's blackboard from state. Runs on any thread and next to other actors', so it only reads the registry
// and the source, and writes only `board`. True if something the actor's selector reads has changed.
template <typename Board, typename Source>
using BlackboardFill = bool (*)(const Source& source, const entt::registry& registry, entt::entity entity,
                                Board& board);

// The actors whose blackboard changed in a way their selector should hear of, until the main thread marks them. Filled
// by one UpdateBlackboards at a time, and marked only once that has completed.
class BlackboardChanges
{
public:
	void Add(entt::entity entity);
	// Main thread: marks each actor that still exists for its selector, and forgets them all. Returns how many were
	// waiting.
	size_t Mark(entt::registry& registry);
	const std::vector<entt::entity>& GetActors() const;

private:
	std::vector<entt::entity> m_actors;
};

// One chunk's work.
template <typename Board, typename Source>
struct BlackboardChunk
{
	const Source* source;
	const entt::registry* registry;
	BlackboardFill<Board, Source> fill;
	const entt::entity* actors;
	Board* const* boards;
	uint8_t* changed;

	void operator()(size_t first, size_t last) const
	{
		for (size_t index = first; index < last; ++index)
		{
			changed[index] = fill(*source, *registry, actors[index], *boards[index]) ? 1 : 0;
		}
	}
};

// Fills the blackboard of every actor that has one and returns when all are done; the calling thread helps. The result
// is the same however many workers there are, none included. The storage of Board, and of whatever `fill` reads, must
// already exist, and nothing may change the registry while this runs.
template <typename Board, typename Source>
void UpdateBlackboards(Jobs::JobSystem& jobs, entt::registry& registry, const Source& source,
                       BlackboardFill<Board, Source> fill, BlackboardChanges& changes, size_t chunk = BLACKBOARD_CHUNK)
{
	static_assert(Net::KNOWLEDGE_OF<Board> == Net::Knowledge::BLACKBOARD, "A blackboard job writes only blackboards");

	std::vector<entt::entity> actors;
	std::vector<Board*> boards;
	for (auto [entity, board] : registry.view<Board>().each())
	{
		actors.push_back(entity);
		boards.push_back(&board);
	}
	if (actors.empty())
	{
		return;
	}
	std::vector<uint8_t> changed(actors.size(), 0);
	const BlackboardChunk<Board, Source> work{&source,       &registry,      fill,
	                                          actors.data(), boards.data(), changed.data()};
	jobs.Wait(jobs.ParallelFor(0, actors.size(), chunk, work));
	// In the order the actors were listed, whichever job finished first.
	for (size_t index = 0; index < actors.size(); ++index)
	{
		if (changed[index] != 0)
		{
			changes.Add(actors[index]);
		}
	}
}
}  // namespace Struktur::Gameplay

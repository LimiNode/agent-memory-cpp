#pragma once
#ifndef AGENT_MEMORY_HEADER_STORAGE_EPISODE_MEMORY_HPP_INCLUDED
#define AGENT_MEMORY_HEADER_STORAGE_EPISODE_MEMORY_HPP_INCLUDED

namespace agent_memory::experimental {

/// NotFound describes absent destination publication, not a missing bound source.
/// Required source absence is Unavailable; it cannot prove the episode stale.
enum class EpisodeReadStatus { Current, Historical, Stale, NotFound, Denied, Unavailable };

/// Completion is relative to the supplied candidate window and access scope.
enum class EpisodeSearchStatus { Complete, Unavailable };

} // namespace agent_memory::experimental
#endif

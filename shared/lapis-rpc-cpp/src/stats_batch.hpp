// Stats waiting to be sent: merging newer values in, and cutting a batch that
// fits one statsUpdated call. No IO, no clock.
#ifndef LAPIS_RPC_STATS_BATCH_HPP
#define LAPIS_RPC_STATS_BATCH_HPP

#include <cstddef>

#include "lapis/rpc/types.hpp"

namespace lapis::rpc::detail {

// The protocol's bound on the entries of one call.
constexpr std::size_t kMaxStatsPerCall = 100;
// A batch's estimated encoded size stays under this, far below the 64 KiB line.
constexpr std::size_t kMaxStatsBatchBytes = 48 * 1024;
// The engine's cap on distinct stat names of a game on a platform.
constexpr std::size_t kMaxStatNamesPerRun = 10000;

// `older` with the values of `newer` laid over it: the newer value of a name wins.
void merge_stats(Stats& older, Stats newer);

// Removes and returns the first entries of `pending` (in name order), at most
// kMaxStatsPerCall and within kMaxStatsBatchBytes; at least one entry when
// `pending` has any.
Stats take_batch(Stats& pending);

}  // namespace lapis::rpc::detail

#endif

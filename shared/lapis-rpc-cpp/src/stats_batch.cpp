#include "stats_batch.hpp"

#include <utility>

namespace lapis::rpc::detail {
namespace {

// An upper bound on what one entry adds to the line: a name of control
// characters is escaped as \u00XX (6 bytes each), plus quotes, colon, comma and
// the longest number nlohmann writes.
std::size_t estimate(const std::string& name) {
    return 6 * name.size() + 32;
}

}  // namespace

void merge_stats(Stats& older, Stats newer) {
    for (auto& [name, value] : newer.values) {
        older.values[name] = value;
    }
}

Stats take_batch(Stats& pending) {
    Stats batch{pending.platform, {}};
    std::size_t bytes = 0;
    auto entry = pending.values.begin();
    while (entry != pending.values.end() && batch.values.size() < kMaxStatsPerCall) {
        const std::size_t size = estimate(entry->first);
        if (!batch.values.empty() && bytes + size > kMaxStatsBatchBytes) {
            break;
        }
        bytes += size;
        batch.values.insert(pending.values.extract(entry++));
    }
    return batch;
}

}  // namespace lapis::rpc::detail

// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"
#include <algorithm>
#include <numeric>
#include <utility>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {

    ContextPlan plan;
    for (const auto& item : items) plan.total_tokens += item.tokens;
    if (plan.total_tokens <= budget) {
        plan.keep.resize(items.size());
        std::iota(plan.keep.begin(), plan.keep.end(), std::size_t{0});
        return plan;
    }

    MinHeap<std::pair<int, std::size_t>> candidates;
    const std::size_t recent_begin = items.size() - std::min(keep_recent, items.size());
    for (std::size_t i = 0; i < recent_begin; ++i) {
        if (items[i].role != Role::System && !items[i].pinned) {
            candidates.push({drop_rank(items[i].role), i});
        }
    }

    std::vector<bool> kept(items.size(), true);
    while (plan.total_tokens > budget && !candidates.empty()) {
        const std::size_t i = candidates.pop().second;
        kept[i] = false;
        plan.total_tokens -= items[i].tokens;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (kept[i]) plan.keep.push_back(i);
    }
    plan.over_budget = plan.total_tokens > budget;
    return plan;
}

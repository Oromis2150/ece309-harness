// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"
#include <algorithm>
#include <unordered_set>
#include <utility>

bool DepGraph::add_node(const std::string& name) {
    return requires_.try_emplace(name).second;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    const auto it = requires_.find(from);
    if (it == requires_.end()) return false;
    auto& edges = it->second;
    if (std::find(edges.begin(), edges.end(), to) != edges.end()) return false;
    auto& dependents = required_by_[to];
    dependents.push_back(from);
    try {
        edges.push_back(to);
    } catch (...) {
        dependents.pop_back();
        throw;
    }
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    static const std::vector<std::string> none;
    const auto it = requires_.find(name);
    return it == requires_.end() ? none : it->second;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    if (!has_node(root)) {
        *error = "unknown: " + root;
        return false;
    }

    // Each frame will remember the next edge to check after its child finishes
    struct Frame {
        std::string name;
        std::size_t next_edge = 0;
    };

    enum class Color { Gray, Black }; // Not in Colors == White
    std::unordered_map<std::string, Color> colors{{root, Color::Gray}};
    std::vector<Frame> path{{root}};
    std::vector<std::string> order;

    while (!path.empty()) {
        Frame& current = path.back();
        const auto& children = requires_.at(current.name);
        if (current.next_edge == children.size()) {
            colors.at(current.name) = Color::Black;
            order.push_back(current.name);
            path.pop_back();
            continue;
        }

        const std::string& child = children[current.next_edge++];
        if (!has_node(child)) {
            *error = "missing: " + child + " (required by " + current.name + ")";
            return false;
        }
        const auto mark = colors.try_emplace(child, Color::Gray);
        if (mark.second) {
            path.push_back({child});
        } else if (mark.first->second == Color:: Gray) {
            const auto start = std::find_if(path.begin(), path.end(), [&](const Frame& frame) { return frame.name == child; });
            *error = "cycle: ";
            for (auto it = start; it != path.end(); ++it) *error += it->name + " -> ";
            *error += child;
            return false;
        }
    }
    *out = std::move(order);
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::unordered_set<std::string> seen{name};
    std::vector<std::string> level{name}, result;

    while (!level.empty()) {
        std::vector<std::string> next;
        for (const auto& target : level) {
            const auto it = required_by_.find(target);
            if (it == required_by_.end()) continue;
            for (const auto& dependent : it->second) {
                if (seen.insert(dependent).second) next.push_back(dependent);
            }
        }
        std::sort(next.begin(), next.end());
        result.insert(result.end(), next.begin(), next.end());
        level = std::move(next);
    }
    return result;
}

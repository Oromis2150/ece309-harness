// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <map>
#include <numeric>
#include <random>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

namespace {
    using Timer = std::chrono::steady_clock;
    double elapsed_ms(Timer::time_point start) {
        return std::chrono::duration<double, std::milli>(Timer::now() - start).count();
    }

    std::vector<std::uint64_t> ascending_ids(const MemoryIndex& t) {
        std::vector<std::uint64_t> ids;
        t.for_each_in_order([&](const MemoryRecord& rec) { ids.push_back(rec.id); });
        return ids;
    }
} // namespace

// Test 1:

TEST(heap_empty_and_custom_order) {
    MinHeap<int, std::greater<int>> h;
    CHECK_THROWS(h.pop(), std::out_of_range);
    CHECK_THROWS(h.top(), std::out_of_range);
    h.push(2);
    h.push(5);
    CHECK_EQ(h.pop(), 5);
    h.clear();
    CHECK(h.empty());
    const std::vector<int> v{4, 1, 2, 2};
    CHECK(top_k(v, 0).empty());
    CHECK(top_k(std::vector<int>{}, 9).empty());
    CHECK_EQ(top_k(v, 9, std::greater<int>{}), (std::vector<int>{1, 2, 2, 4}));
}

// Test 2:

TEST(heap_random_top_k_and_timings) {
    std::mt19937 rng(309);
    std::uniform_int_distribution<int> pick(-50000, 50000);
    std::vector<int> data(100000);
    for (int& x : data) x = pick(rng);
    std::array<double, 5> heap_ms{}, sort_ms{};
    for (std::size_t trial = 0; trial < heap_ms.size(); ++trial) {
        auto start = Timer::now();
        auto best = top_k(data, 10);
        heap_ms[trial] = elapsed_ms(start);
        auto reference = data;
        start = Timer::now();
        std::sort(reference.begin(), reference.end(), std::greater<int>{});
        sort_ms[trial] = elapsed_ms(start);
        reference.resize(10);
        REQUIRE(best == reference);
    }
    std::sort(heap_ms.begin(), heap_ms.end());
    std::sort(sort_ms.begin(), sort_ms.end());
    std::printf("100000 integers, k=10, median ms: heap %.4f, sort %.4f\n", heap_ms[2], sort_ms[2]);
}

// Test 3:

TEST(lru_capacity_zero_and_one) {
    LruCache<int, std::string> zero(0), one(1);
    zero.put(8, "unused");
    CHECK(zero.get(8) == nullptr);
    CHECK_EQ(zero.size(), 0u);
    CHECK_EQ(zero.stats().misses, 1u);
    CHECK_EQ(zero.stats().evictions, 0u);

    one.put(1, "old");
    one.put(1, "revised");
    const auto* value = one.get(1);
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, std::string("revised"));
    one.put(2, "next");
    CHECK(!one.contains(1));
    CHECK(one.contains(2));
    CHECK(one.get(1) == nullptr);
    CHECK_EQ(one.stats().hits, 1u);
    CHECK_EQ(one.stats().misses, 1u);
    CHECK_EQ(one.stats().evictions, 1u);
    one.clear();
    CHECK(one.keys_mru_to_lru().empty());
    CHECK_EQ(one.stats().evictions, 1u);
    one.put(3, "reused");
    CHECK(one.contains(3));
}

// Test 4:

TEST(lru_erase_head_middle_tail_and_singleton) {
    LruCache<int, int> c(4);
    for (int i = 1; i <= 4; ++i) c.put(i, i);
    CHECK(!c.erase(9));
    CHECK(c.erase(4));      // head
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{3, 2, 1}));
    CHECK(c.erase(2));      // middle
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{3, 1}));
    CHECK(c.erase(1));      // tail
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{3}));
    CHECK(c.erase(3));
    CHECK(c.keys_mru_to_lru().empty());
    CHECK_EQ(c.stats().evictions, 0u);
}

// Test 5:

TEST(bst_height_duplicate_and_root_splices) {
    MemoryIndex t;
    CHECK_EQ(t.height(), 0u);
    CHECK(!t.remove(4));                                
    for (std::uint64_t id : {4, 2, 6}) {                
        REQUIRE(t.insert({id, "original"}));
    }
    CHECK_EQ(t.height(), 2u);
    CHECK(!t.insert({4, "replacement"}));
    REQUIRE(t.find(4) != nullptr);
    CHECK_EQ(t.find(4)->text, std::string("original"));
    CHECK(t.remove(6));
    CHECK(t.remove(4));
    CHECK_EQ(ascending_ids(t), (std::vector<std::uint64_t>{2}));
    CHECK_EQ(t.height(), 1u);
    CHECK(t.remove(2));
    CHECK_EQ(t.size(), 0u);
    CHECK_EQ(t.height(), 0u);
}

// Test 6:

TEST(bst_random_operations_match_ref) {
    MemoryIndex t;
    std::map<std::uint64_t, std::string> reference;
    std::mt19937 rng(401);
    for (int step = 0; step < 6000; ++step) {
        const auto id = rng() % 251;
        const std::string value = std::to_string(step);
        if (rng() % 2) {
            CHECK_EQ(t.insert({id, value}), reference.emplace(id, value).second);
        } else {
            CHECK_EQ(t.remove(id), reference.erase(id) == 1);
        }
        CHECK_EQ(t.size(), reference.size());
        if (step % 100 == 0) {
            std::vector<std::uint64_t> want;
            for (const auto& [key, text] : reference) {
                want.push_back(key);
                REQUIRE(t.find(key) != nullptr);
                CHECK_EQ(t.find(key)->text, text);
            }
            CHECK_EQ(ascending_ids(t), want);
        }
    }
}

// Test 7:

TEST(bst_root_successor_has_right_child) {
    MemoryIndex t;
    for (std::uint64_t id : {40, 20, 70, 10, 30, 50, 80, 55}) {
        REQUIRE(t.insert({id, std::to_string(id)}));
    }
    REQUIRE(t.remove(40));      // 50 will replace 40, and 55 will take 50's old position
    CHECK_EQ(ascending_ids(t), (std::vector<std::uint64_t>{10, 20, 30, 50, 55, 70, 80}));
    REQUIRE(t.find(50) && t.find(55));
    CHECK_EQ(t.find(50)->text, std::string("50"));
    CHECK_EQ(t.find(55)->text, std::string("55"));
    CHECK_EQ(t.size(), 7u);
    t.clear();
    t.clear();
    CHECK_EQ(t.height(), 0u);
}

// Test 8 (AVL TEST):

TEST(bst_avl_seq_insert_and_random_removal) {
    std::vector<std::uint64_t> ids(10000);
    std::iota(ids.begin(), ids.end(), 1u);
    MemoryIndex t;
    auto start = Timer::now();
    for (auto id : ids) REQUIRE(t.insert({id, ""}));
    const double insert_ms = elapsed_ms(start);
    const auto full_height = t.height();
    std::mt19937 rng(309);
    std::shuffle(ids.begin(), ids.end(), rng);
    start = Timer::now();
    for (std::size_t i = 0; i < ids.size() / 2; ++i) REQUIRE(t.remove(ids[i]));
    const double remove_ms = elapsed_ms(start);
    std::printf("10000 sequential inserts: height %zu, %.4f ms; 5000 shuffled removals: height %zu, %.4f ms\n", full_height, insert_ms, t.height(), remove_ms);
    CHECK_EQ(t.size(), 5000u);
    CHECK(full_height <= 20);
    CHECK(t.height() <= 18);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        REQUIRE((t.find(ids[i]) != nullptr) == (i >= ids.size() / 2));
    }
}

// Test 9:

TEST(ctx_protected_overflow_exact_fit) {
    std::vector<ContextItem> items{{Role::System, 9, false}, {Role::Tool, 7, true}, {Role::User, 8, false}, {Role::Assistant, 5, false}};
    auto p = select_context(items, 0, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 3}));
    CHECK_EQ(p.total_tokens, 21u);
    CHECK(p.over_budget);
    p = select_context(items, 21, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 3}));
    CHECK(!p.over_budget);
    p = select_context(items, 1, 100);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 2, 3}));
    CHECK_EQ(p.total_tokens, 29u);
    CHECK(p.over_budget);
    CHECK(select_context({}, 0, 100).keep.empty());
}

// Test 10:

TEST(pol_names_args_and_empty_patterns) {
    using Kind = Decision::Kind;
    AllowlistPolicy allowed({"cat", "git"});
    ConfirmPolicy confirm({"git"});
    ArgumentPatternPolicy patterns({"", "forbidden phrase", ";"});
    const CommandRequest cat{"cat", {"notes"}, ""}, git{"git", {}, ""}, other{"CAT", {}, ""};
    CHECK(allowed.evaluate(cat).kind == Kind::Allow);
    auto denied = allowed.evaluate(other);
    CHECK(denied.kind == Kind::Deny && denied.policy == "allowlist" && !denied.reason.empty());
    CHECK(confirm.evaluate(cat).kind == Kind::Allow);
    auto ask = confirm.evaluate(git);
    CHECK(ask.kind == Kind::Ask && ask.policy == "confirm" && !ask.reason.empty());
    CHECK(patterns.evaluate(cat).kind == Kind::Allow);
    CHECK(patterns.evaluate({"forbidden", {"phrase"}, ""}).kind == Kind::Deny);
    CHECK(patterns.evaluate({"cat", {"name;"}, ""}).kind == Kind::Deny);
}

// Test 11:

TEST(pol_chain_empty_nested_all_allow) {
    using Kind = Decision::Kind;
    PolicyChain chain;
    const CommandRequest req{"git", {}, ""};
    CHECK(!chain.add(nullptr));
    CHECK_EQ(chain.size(), 0u);
    auto d = chain.evaluate(req);
    CHECK(d.kind == Kind::Deny && d.policy == "chain" && !d.reason.empty());
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Kind::Allow, "first")));
    d = chain.evaluate(req);
    CHECK(d.kind == Kind::Allow && d.policy == "chain" && !d.reason.empty());
    auto nested = std::make_unique<PolicyChain>();
    auto* inner = nested.get();
    inner->add(std::move(nested));
    d = chain.evaluate(req);
    CHECK(d.kind == Kind::Ask && d.policy == "approval" && d.reason == "fixed ask");
    inner->add(std::make_unique<FixedPolicy>(Kind::Deny, "veto"));
    d = chain.evaluate(req);
    CHECK(d.kind == Kind::Deny && d.policy == "veto" && d.reason == "fixed deny");
}

// Test 12:

TEST(graph_cycles_report_only_active_suffix) {
    DepGraph graph;
    std::vector<std::string> order;
    std::string error;

    for (const char* name : {"start", "a", "b"}) {
        REQUIRE(graph.add_node(name));
    }
    REQUIRE(graph.add_edge("start", "a"));
    REQUIRE(graph.add_edge("a", "b"));
    REQUIRE(graph.add_edge("b", "c"));

    // Reference c before it exists
    REQUIRE(!graph.order_from("start", &order, &error));
    CHECK_EQ(error, std::string("missing: c (required by b)"));

    // Adding c repairs it
    REQUIRE(graph.add_node("c"));
    REQUIRE(graph.order_from("start", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a", "start"}));

    // Close cycle at a
    REQUIRE(graph.add_edge("c", "a"));
    REQUIRE(!graph.order_from("start", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));

    REQUIRE(graph.add_node("self"));
    REQUIRE(graph.add_edge("self", "self"));
    REQUIRE(!graph.order_from("self", &order, &error));
    CHECK_EQ(error, std::string("cycle: self -> self"));
}

// Test 13:

TEST(graph_dependents_by_dist_then_name) {
    DepGraph g;
    for (const char* n : {"z", "b", "c", "a"}) g.add_node(n);
    g.add_edge("z", "missing");
    g.add_edge("b", "missing");
    g.add_edge("c", "b");
    g.add_edge("a", "z");
    g.add_edge("c", "z");
    g.add_edge("z", "c");
    CHECK_EQ(g.dependents("missing"), (std::vector<std::string>{"b", "z", "a", "c"}));
    CHECK_EQ(g.dependents("z"), (std::vector<std::string>{"a", "c"}));
    CHECK(g.dependents("unmentioned").empty());
}

// Test 14:

TEST(index_search_matches_scan_print_cost) {
    SkillIndex example;
    example.add(2, "Meter, METER! analog");
    example.add(7, "meter");
    const auto* postings = example.postings("meter");
    REQUIRE(postings != nullptr);
    CHECK_EQ(*postings, (std::vector<std::size_t>{2, 7}));

    std::vector<std::string> queries;
    for (int i = 0; i < 24; i++) {
        queries.push_back("topic" + std::to_string((i * 7) % 97) + "group" + std::to_string((i * 3) % 31));
    }

    for (int count : {100, 1000, 5000}) {
        SkillIndex index;
        std::vector<std::string> docs;
        for (int i = 0; i < count; ++i) {
            const std::string topic = "topic" + std::to_string(i % 97);
            const std::string group = "group" + std::to_string(i % 31);
            docs.push_back("Skill " + std::to_string(i) + " " + topic + " " + group + " " + topic);
            index.add(i, docs.back());
        }

        std::vector<std::vector<std::size_t>> indexed, scanned;
        indexed.reserve(queries.size());
        scanned.reserve(queries.size());

        auto start = Timer::now();
        for (const auto& query : queries) {
            indexed.push_back(index.search(query, 5));
        }
        const double index_ms = elapsed_ms(start) / queries.size();

        start = Timer::now();
        for (const auto& query : queries) {
            scanned.push_back(linear_search(docs, query, 5));
        }
        const double scan_ms = elapsed_ms(start) / queries.size();

        CHECK(indexed == scanned);
        std::printf("%d documents, mean ms/query: index %.6f, scan %.6f\n", count, index_ms, scan_ms);
    }
}



int main(int argc, char** argv) { return mt::run_all(argc, argv); }

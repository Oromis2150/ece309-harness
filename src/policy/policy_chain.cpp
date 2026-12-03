// src/policy/policy_chain.cpp — YOU IMPLEMENT. Spec §5.3.

#include "policy/policy_chain.h"

#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    if (!child) return false;
    children_.push_back(std::move(child));
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    if (children_.empty()) return Decision::deny("no policies configured", name());
    Decision result = Decision::allow("all policies allowed the command", name());
    for (const auto& child : children_) {
        Decision d = child->evaluate(req);
        if (d.kind == Decision::Kind::Deny) return d;
        if (d.kind == Decision::Kind::Ask && result.kind == Decision::Kind::Allow) result = std::move(d);
    }
    return result;
}

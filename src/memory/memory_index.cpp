// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"

MemoryIndex::~MemoryIndex() { clear(); }

int MemoryIndex::node_height(const Node* n) noexcept { return n ? n->height : 0; }

int MemoryIndex::balance(const Node* n) noexcept {
    return node_height(n->left) - node_height(n->right);
}

void MemoryIndex::refresh(Node* n) noexcept {
    n->height = 1 + std::max(node_height(n->left), node_height(n->right));
}

MemoryIndex::Node* MemoryIndex::rotate_left(Node* n) noexcept {
    Node* pivot = n->right;
    n->right = pivot->left;
    pivot->left = n;
    refresh(n);
    refresh(pivot);
    return pivot;
}

MemoryIndex::Node* MemoryIndex::rotate_right(Node* n) noexcept {
    Node* pivot = n->left;
    n->left = pivot->right;
    pivot->right = n;
    refresh(n);
    refresh(pivot);
    return pivot;
}

MemoryIndex::Node* MemoryIndex::rebalance(Node* n) noexcept {
    refresh(n);
    if (balance(n) > 1) {
        if (balance(n->left) < 0) n->left = rotate_left(n->left);
        return rotate_right(n);
    }
    if (balance(n) < -1) {
        if (balance(n->right) > 0) n->right = rotate_right(n->right);
        return rotate_left(n);
    }
    return n;
}

bool MemoryIndex::insert_at(Node*& n, MemoryRecord& rec) {
    if (!n) {
        n = new Node{std::move(rec)};
        return true;
    }
    if (rec.id == n->rec.id) return false;
    Node*& child = rec.id < n->rec.id ? n->left : n->right;
    if (!insert_at(child, rec)) return false;
    n = rebalance(n);
    return true;
}

bool MemoryIndex::insert(MemoryRecord rec) {
    if (!insert_at(root_, rec)) return false;
    ++count_;
    return true;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* n = root_;
    while (n) {
        if (id == n->rec.id) return &n->rec;
        n = id < n->rec.id ? n->left : n->right;
    }
    return nullptr;
}

bool MemoryIndex::remove_at(Node*& n, std::uint64_t id) {
    if (!n) return false;
    if (id != n->rec.id) {
        Node*& child = id < n->rec.id ? n->left : n->right;
        if (!remove_at(child, id)) return false;
    } else if (n->left && n->right) {
        Node* successor = n->right;
        while (successor->left) successor = successor->left;
        n->rec = std::move(successor->rec);
        remove_at(n->right, n->rec.id);
    } else {
        Node* victim = n;
        n = victim->left ? victim->left : victim->right;
        delete victim;
        return true;
    }
    n = rebalance(n);
    return true;
}

bool MemoryIndex::remove(std::uint64_t id) {
    if (!remove_at(root_, id)) return false;
    --count_;
    return true;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    return node_height(root_);
}

void MemoryIndex::visit(const Node* n, const std::function<void(const MemoryRecord&)>& fn) {
    if (!n) return;
    visit(n->left, fn);
    fn(n->rec);
    visit(n->right, fn);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    visit(root_, fn);
}

void MemoryIndex::destroy(Node* n) noexcept {
    if (!n) return;
    destroy(n->left);
    destroy(n->right);
    delete n;
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

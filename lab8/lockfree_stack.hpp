#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>


template <typename T>
struct Node {
    T data;
    Node<T>* next;
    uint64_t version;

    Node() : data(), next(nullptr), version(0) {}
    explicit Node(T value) : data(std::move(value)), next(nullptr), version(0) {}
    Node(T value, Node<T>* next_node, uint64_t ver)
        : data(std::move(value)), next(next_node), version(ver) {}
};

template <typename T>
class LockFreeVersionedStack {
public:
    using NodePtr = Node<T>*;
    using AtomicNodePtr = std::atomic<NodePtr>;
    using AtomicVersion = std::atomic<uint64_t>;

    struct VersionedHead {
        AtomicVersion version;
        AtomicNodePtr head;

        VersionedHead() : version(0), head(nullptr) {}
    };

    explicit LockFreeVersionedStack(size_t readers_num)
        : stack_(),
          subscribers_(new AtomicVersion[readers_num]),
          subs_num_(readers_num),
          trash_(),
          stop_flag_(false) {
        for (size_t i = 0; i < subs_num_; ++i) {
            subscribers_[i].store(0);
        }
    }

    ~LockFreeVersionedStack() {
        while (pop()) {
        }
        for (NodePtr node : trash_) {
            delete node;
        }
        trash_.clear();
        delete[] subscribers_;
    }

    LockFreeVersionedStack(const LockFreeVersionedStack&) = delete;
    LockFreeVersionedStack& operator=(const LockFreeVersionedStack&) = delete;

    void push(T value) {
        NodePtr new_node = new Node<T>;
        new_node->data = std::move(value);
        new_node->next = stack_.head.load();
        new_node->version = stack_.version.load() + 1;

        stack_.head.store(new_node);
        ++(stack_.version);
    }

    bool pop() {
        NodePtr old_node = stack_.head.load();
        if (old_node == nullptr) {
            return false;
        }

        NodePtr new_first_node = old_node->next;
        if (new_first_node != nullptr) {
            new_first_node->version = stack_.version.load() + 1;
        }

        stack_.head.store(new_first_node);
        ++(stack_.version);

        update_trash(old_node);
        return true;
    }

    // Снимает несколько верхних узлов одной операцией и публикует одну версию.
    bool pop_many(size_t count) {
        if (count == 0) {
            return false;
        }
        NodePtr old_head = stack_.head.load();
        if (old_head == nullptr) {
            return false;
        }

        NodePtr new_head = old_head;
        size_t removed = 0;
        while (removed < count && new_head != nullptr) {
            new_head = new_head->next;
            ++removed;
        }
        if (removed == 0) {
            return false;
        }

        const uint64_t new_version = stack_.version.load() + 1;

        NodePtr cur = old_head;
        for (size_t i = 0; i < removed; ++i) {
            cur->version = new_version;
            cur = cur->next;
        }
        if (new_head != nullptr) {
            new_head->version = new_version;
        }

        stack_.head.store(new_head);
        ++(stack_.version);

        cur = old_head;
        for (size_t i = 0; i < removed; ++i) {
            NodePtr next = cur->next;
            trash_.push_back(cur);
            cur = next;
        }
        cleanup_trash();
        return true;
    }

    bool peek(T& out) const {
        NodePtr node = stack_.head.load();
        if (node == nullptr) {
            return false;
        }
        out = node->data;
        return true;
    }

    bool subscribe(const unsigned int& id, NodePtr& stack_ptr) {
        auto& sub = subscribers_[id];

        while (sub.load(std::memory_order_relaxed) ==
               stack_.version.load(std::memory_order_relaxed)) {
            if (stop_flag_.load(std::memory_order_relaxed)) {
                return false;
            }
        }

        auto readed_version = sub.load(std::memory_order_relaxed);
        while (!sub.compare_exchange_strong(
            readed_version, stack_.version.load(std::memory_order_relaxed))) {
            if (stop_flag_.load(std::memory_order_relaxed)) {
                return false;
            }
        }

        stack_ptr = stack_.head.load(std::memory_order_acquire);
        return true;
    }


    void unsubscribe(const unsigned int& id) {
        subscribers_[id].store(0);
    }

    void stop() {
        stop_flag_.store(true);
    }

    bool is_stopped() const {
        return stop_flag_.load();
    }

    uint64_t last_version() const {
        return stack_.version.load();
    }

private:

    void update_trash(NodePtr old_node) {
        trash_.push_back(old_node);
        cleanup_trash();
    }

    void cleanup_trash() {
        uint64_t min_version = (std::numeric_limits<uint64_t>::max)();
        for (size_t i = 0; i < subs_num_; ++i) {
            uint64_t version = subscribers_[i].load();
            if (version == 0) {
                continue;
            }
            if (version < min_version) {
                min_version = version;
            }
        }

        for (size_t i = 0; i < trash_.size();) {
            if (trash_[i]->version < min_version) {
                delete trash_[i];
                trash_.erase(trash_.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }

    VersionedHead stack_;
    AtomicVersion* subscribers_;
    size_t subs_num_;
    std::vector<NodePtr> trash_;
    std::atomic<bool> stop_flag_;
};

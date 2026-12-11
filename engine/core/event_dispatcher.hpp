#pragma once
#include "engine/core/event_queue.hpp"
#include <algorithm>
#include <functional>
#include <memory>
#include <stdexcept>

namespace omg {
// Owner-thread only, including subscription destruction. The owner key identifies one
// listener on this channel. Destroy its subscription before destroying callback dependencies.
template <class Event> class EventDispatcher {
    struct Listener {
        const void *owner;
        std::function<void(const Event &)> callback;
        bool active{true};
    };

  public:
    class Subscription {
      public:
        Subscription() = default;
        Subscription(Subscription &&) noexcept = default;
        Subscription &operator=(Subscription &&other) noexcept {
            if (this != &other) {
                reset();
                listener_ = std::move(other.listener_);
            }
            return *this;
        }
        ~Subscription() { reset(); }
        void reset() noexcept {
            if (listener_)
                listener_->active = false;
            listener_.reset();
        }

      private:
        friend class EventDispatcher;
        explicit Subscription(std::shared_ptr<Listener> listener)
            : listener_(std::move(listener)) {}
        std::shared_ptr<Listener> listener_;
    };

    EventDispatcher() = default;
    EventDispatcher(const EventDispatcher &) = delete;
    EventDispatcher &operator=(const EventDispatcher &) = delete;

    Subscription subscribe(const void *owner, std::function<void(const Event &)> callback) {
        if (!owner || !callback)
            throw std::invalid_argument("Event subscription requires an owner and callback");
        std::erase_if(listeners_, [](const auto &weak) { return weak.expired(); });
        for (const auto &weak : listeners_) {
            auto entry = weak.lock();
            if (entry && entry->active && entry->owner == owner)
                throw std::logic_error("Duplicate event subscription");
        }
        auto listener = std::make_shared<Listener>(Listener{owner, std::move(callback)});
        listeners_.push_back(listener);
        return Subscription(std::move(listener));
    }

    bool observed() const {
        return std::ranges::any_of(listeners_, [](const auto &weak) { return !weak.expired(); });
    }
    void post(Event event) { queue_.push(std::move(event)); }

    // Callbacks may unsubscribe or post. New subscriptions and posts take effect next batch.
    // An escaping callback exception aborts the current batch; newly posted events remain queued.
    void dispatch() {
        if (dispatching_ || queue_.empty())
            return;
        struct Guard {
            bool &flag;
            ~Guard() { flag = false; }
        } guard{dispatching_};
        dispatching_ = true;
        auto listeners = listeners_;
        for (const auto &event : queue_.drain()) {
            for (const auto &weak : listeners)
                if (auto listener = weak.lock(); listener && listener->active)
                    listener->callback(event);
        }
    }

  private:
    EventQueue<Event> queue_;
    std::vector<std::weak_ptr<Listener>> listeners_;
    bool dispatching_{};
};
} // namespace omg

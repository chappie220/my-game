#pragma once

#include "engine/core/event_dispatcher.hpp"
#include "engine/core/events.hpp"
#include "engine/resources/resource_store.hpp"
#include "engine/threading/task_system.hpp"

#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory_resource>
#include <string>
#include <typeindex>

namespace omg {
enum class ResourceType { shader, texture, mesh, material, audio };
enum class ResourceState { unloaded, loading, ready, failed };
struct ResourceId {
    ResourceType type;
    std::string name;
    auto operator<=>(const ResourceId &) const = default;
};

struct CpuResourceTag;
struct ResourceNotification {
    ResourceEvent event;
    ResourceId asset;
    Handle<CpuResourceTag> handle;
};
template <class T> struct ResourceHandle {
    Handle<CpuResourceTag> id;
    bool operator==(const ResourceHandle &) const = default;
};

// Owner-thread catalog. Worker closures own independent publication slots.
class ResourceManager {
    struct Publication {
        std::shared_ptr<const void> data;
    };
    struct Entry {
        ResourceId id;
        std::type_index representation;
        std::shared_ptr<Publication> publication;
        std::size_t references{1};
        std::optional<Task> task;
        bool reported{};
    };

  public:
    explicit ResourceManager(TaskSystem &workers,
                             std::pmr::memory_resource *memory = std::pmr::get_default_resource())
        : workers_(workers),
          index_(memory ? memory : throw std::invalid_argument("missing index allocator")) {}

    EventDispatcher<ResourceNotification> &events() { return events_; }

    // Observe terminal publications on the owner thread. Worker bodies never call clients.
    void dispatchEvents() {
        if (events_.observed()) {
            entries_.each([this](auto handle, Entry &entry) {
                if (entry.reported)
                    return;
                const auto state = entry.task->state();
                if (state == TaskState::completed || state == TaskState::failed || state == TaskState::cancelled) {
                    events_.post({state == TaskState::completed ? ResourceEvent::loaded : ResourceEvent::failed,
                                  entry.id, handle});
                    entry.reported = true;
                }
            });
        }
        events_.dispatch();
    }

    template <class T, class Loader>
    ResourceHandle<T> request(ResourceType type, std::string name, Loader load) {
        if (name.empty())
            throw std::invalid_argument("empty resource name");
        ResourceId id{type, std::move(name)};
        if (auto it = index_.find(id); it != index_.end()) {
            auto &entry = *entries_.get(it->second);
            if (entry.representation != typeid(T))
                throw std::invalid_argument("conflicting resource representation");
            if (entry.references == std::numeric_limits<std::size_t>::max())
                throw std::length_error("too many resource references");
            ++entry.references;
            return {it->second};
        }
        auto publication = std::make_shared<Publication>();
        auto handle = entries_.emplace(Entry{id, typeid(T), publication, 1, {}});
        try {
            index_.emplace(id, handle);
            entries_.get(handle)->task.emplace(
                workers_.submit([publication, load = std::move(load)]() mutable {
                    publication->data = std::make_shared<const T>(load());
                }));
        } catch (...) {
            index_.erase(id);
            entries_.erase(handle);
            throw;
        }
        return {handle};
    }

    using Bytes = std::vector<std::byte>;
    ResourceHandle<Bytes> requestFile(ResourceType type, const std::filesystem::path &path) {
        const auto absolute = std::filesystem::absolute(path);
        return request<Bytes>(type, absolute.string(), [absolute] {
            std::ifstream file(absolute, std::ios::binary | std::ios::ate);
            const auto length = static_cast<std::streamoff>(file.tellg());
            if (length < 0 || !file.seekg(0))
                throw std::runtime_error("cannot open resource: " + absolute.string());
            Bytes bytes(static_cast<std::size_t>(length));
            if (length && !file.read(reinterpret_cast<char *>(bytes.data()), length))
                throw std::runtime_error("cannot read resource: " + absolute.string());
            return bytes;
        });
    }

    template <class T> ResourceState state(ResourceHandle<T> handle) const {
        auto entry = lookup(handle);
        if (!entry)
            return ResourceState::unloaded;
        switch (entry->task->state()) {
        case TaskState::completed:
            return ResourceState::ready;
        case TaskState::cancelled:
        case TaskState::failed:
            return ResourceState::failed;
        default:
            return ResourceState::loading;
        }
    }
    template <class T> void wait(ResourceHandle<T> handle) const {
        auto entry = lookup(handle);
        if (!entry)
            throw std::out_of_range("expired resource handle");
        entry->task->get();
    }
    template <class T> std::shared_ptr<const T> get(ResourceHandle<T> handle) const {
        auto entry = lookup(handle);
        if (!entry || entry->task->state() != TaskState::completed)
            return {};
        return std::static_pointer_cast<const T>(entry->publication->data);
    }
    template <class T> std::size_t references(ResourceHandle<T> handle) const {
        auto entry = lookup(handle);
        return entry ? entry->references : 0;
    }
    // A shared request must continue to serve its other subscribers. A running
    // loader keeps its publication slot even if the owner releases this handle.
    template <class T> bool cancelIfExclusive(ResourceHandle<T> handle) {
        auto entry = lookup(handle);
        return entry && entry->references == 1 && workers_.cancel(*entry->task);
    }
    template <class T> bool release(ResourceHandle<T> handle) {
        if (!lookup(handle))
            return false;
        auto entry = entries_.get(handle.id);
        if (entry->references == 1) {
            if (events_.observed())
                events_.post({ResourceEvent::unloaded, entry->id, handle.id});
            index_.erase(entry->id);
            entries_.erase(handle.id);
        } else {
            --entry->references;
        }
        return true;
    }

  private:
    template <class T> const Entry *lookup(ResourceHandle<T> handle) const {
        auto entry = entries_.get(handle.id);
        return entry && entry->representation == typeid(T) ? entry : nullptr;
    }
    EventDispatcher<ResourceNotification> events_;
    TaskSystem &workers_;
    ResourceStore<Entry, CpuResourceTag> entries_;
    std::pmr::map<ResourceId, Handle<CpuResourceTag>> index_;
};
} // namespace omg

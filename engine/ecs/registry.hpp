#pragma once

#include "engine/resources/resource_store.hpp"

#include <functional>
#include <tuple>

namespace omg {
struct EntityTag;
using Entity = Handle<EntityTag>;

// A scene declares its supported component types. Structural changes are made
// outside iteration; removing a component invalidates references to it.
template <class... Components> class Registry {
    using Row = std::tuple<std::optional<Components>...>;
    ResourceStore<Row, EntityTag> rows_;

    unsigned iterations_{};
    void requireStructuralAccess() const {
        if (iterations_ != 0)
            throw std::logic_error("structural mutation inside registry query");
    }

public:
    Entity create() {
        requireStructuralAccess();
        return rows_.emplace();
    }
    bool destroy(Entity entity) {
        requireStructuralAccess();
        return rows_.erase(entity);
    }
    bool alive(Entity entity) const { return rows_.get(entity) != nullptr; }

    template <class C, class... Args> C &add(Entity entity, Args &&...args) {
        requireStructuralAccess();
        auto *row = rows_.get(entity);
        if (!row)
            throw std::out_of_range("expired entity");
        return std::get<std::optional<C>>(*row).emplace(std::forward<Args>(args)...);
    }

    template <class C> const C *get(Entity entity) const {
        auto *row = rows_.get(entity);
        if (!row)
            return nullptr;
        const auto &component = std::get<std::optional<C>>(*row);
        return component ? &*component : nullptr;
    }

    template <class C> C *get(Entity entity) {
        return const_cast<C *>(std::as_const(*this).template get<C>(entity));
    }

    template <class C> bool remove(Entity entity) {
        requireStructuralAccess();
        auto *row = rows_.get(entity);
        if (!row)
            return false;
        auto &component = std::get<std::optional<C>>(*row);
        if (!component)
            return false;
        component.reset();
        return true;
    }

    template <class... Required, class F> void each(F &&system) {
        struct Iteration {
            unsigned &count;
            explicit Iteration(unsigned &depth) : count(depth) { ++count; }
            ~Iteration() { --count; }
        } scope(iterations_);
        rows_.each([&](Entity entity, Row &row) {
            if ((std::get<std::optional<Required>>(row).has_value() && ...)) {
                std::invoke(system, entity, *std::get<std::optional<Required>>(row)...);
            }
        });
    }
};
} // namespace omg

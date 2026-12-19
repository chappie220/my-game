#include "engine/physics/snapshot_exchange.hpp"
#include <stdexcept>

namespace omg::physics::rigid {
BodyPage::BodyPage(std::size_t limit, std::pmr::memory_resource &resource)
    : capacity(limit), storage(&resource) {
    if (!capacity)
        throw std::invalid_argument("empty snapshot capacity");
    storage.reserve(capacity);
}
} // namespace omg::physics::rigid

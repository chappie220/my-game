#pragma once
#include <array>
#include <atomic>
#include <exception>
#include <memory_resource>
#include <thread>
#include <utility>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace omg::physics::rigid::runtime {
// The owner executes lane zero. A task is borrowed only until all lanes
// acknowledge its generation. The next phase cannot overlap its write set.
class Workers {
    struct alignas(64) Lane {
        alignas(64) std::byte bytes[4096];
        // Reconstruct the cursor on each batch. Some libraries retain
        // the initial buffer offset across monotonic_resource::release().
        auto scratch() {
            return std::pmr::monotonic_buffer_resource{bytes, sizeof bytes, std::pmr::null_memory_resource()};
        }
        std::exception_ptr error;
        std::atomic<unsigned> done{};
        std::thread thread;
    };
    std::array<Lane, 4> lanes;
    alignas(64) std::atomic<unsigned> phase{};
    unsigned width = 1;
    void *context{};
    void (*invoke)(void *, unsigned, std::pmr::memory_resource &){};

    static unsigned wait(std::atomic<unsigned> &word, unsigned prior) {
        for (unsigned i = 0; i < 4096; ++i) {
            auto current = word.load(std::memory_order_acquire);
            if (current != prior)
                return current;
#if defined(_M_X64) || defined(__SSE2__)
            _mm_pause();
#endif
        }
        word.wait(prior, std::memory_order_acquire);
        return word.load(std::memory_order_acquire);
    }
    void run(unsigned i) {
        auto &lane = lanes[i];
        auto page = lane.scratch();
        try {
            invoke(context, i, page);
        } catch (const std::exception &) {
            lane.error = std::current_exception();
        }
    }
    void serve(unsigned i, unsigned prior) {
        for (;;) {
            prior = wait(phase, prior);
            if (!invoke)
                break;
            run(i);
            lanes[i].done.store(prior, std::memory_order_release);
            lanes[i].done.notify_one();
        }
    }

  public:
    ~Workers() { resize(1); }
    void resize(unsigned n) {
        if (width == n)
            return;
        invoke = nullptr;
        phase.fetch_add(1, std::memory_order_release);
        phase.notify_all();
        for (unsigned i = 1; i < width; ++i)
            lanes[i].thread.join();
        const auto start = phase.load();
        for (width = 1; width < n; ++width) {
            lanes[width].done.store(start);
            lanes[width].thread = std::thread([this, i = width, start] { serve(i, start); });
        }
    }

    template <class F> void batch(std::size_t count, F f) {
        if (width == 1 || count < 2) {
            auto page = lanes[0].scratch();
            f(0, count, page);
            return;
        }
        auto split = [&](unsigned i, std::pmr::memory_resource &page) {
            f(count * i / width, count * (i + 1) / width, page);
        };
        context = &split;
        invoke = [](void *ctx, unsigned i, std::pmr::memory_resource &page) {
            (*static_cast<decltype(split) *>(ctx))(i, page);
        };
        const auto prior = phase.fetch_add(1, std::memory_order_release);
        phase.notify_all();
        run(0);
        for (unsigned i = 1; i < width; ++i)
            wait(lanes[i].done, prior);
        std::exception_ptr error;
        for (unsigned i = 0; i < width; ++i)
            if (lanes[i].error)
                error = std::exchange(lanes[i].error, nullptr);
        if (error)
            std::rethrow_exception(error);
    }
};
} // namespace omg::physics::rigid::runtime

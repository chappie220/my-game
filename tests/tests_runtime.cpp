#include "engine/core/application.hpp"
#include <gtest/gtest.h>
#include <limits>
#include <string>

namespace {
using namespace omg;

class Probe final : public ApplicationHooks {
  public:
    std::string trace;
    char failure{};
    Application *stopDuringUpdate{};
    void record(char stage) {
        trace += stage;
        if (failure == stage)
            throw std::runtime_error("injected failure");
    }
    void initialize() override { record('I'); }
    void startup() override { record('S'); }
    FrameAction poll() override {
        record('P');
        return rendered ? FrameAction::quit : FrameAction::render;
    }
    void update(const FrameTiming &) override {
        record('U');
        if (stopDuringUpdate)
            stopDuringUpdate->shutdown();
    }
    void render() override {
        record('R');
        rendered = true;
    }
    void shutdown() noexcept override { trace += 'X'; }

  private:
    bool rendered{};
};

TEST(Application, OrdersHooksAndShutsDownExactlyOnce) {
    Probe probe;
    Application app(probe);
    app.run();
    app.shutdown();
    EXPECT_THROW(app.run(), std::logic_error);
    EXPECT_EQ(probe.trace, "ISPURPX");
}
TEST(Application, RollsBackPartialInitializationStartupAndFrameFailures) {
    for (std::string prefix : {"I", "IS", "ISP", "ISPU", "ISPUR"}) {
        Probe probe;
        Application app(probe);
        probe.failure = prefix.back();
        EXPECT_THROW(app.run(), std::runtime_error);
        app.shutdown();
        EXPECT_EQ(probe.trace, prefix + 'X');
    }
}
TEST(Application, UpdateCanRequestOrderlyShutdownBeforeRender) {
    Probe probe;
    Application app(probe);
    probe.stopDuringUpdate = &app;
    app.run();
    EXPECT_EQ(probe.trace, "ISPUX");
}
TEST(FrameClock, PauseScaleSuspensionAndDroppedBudget) {
    FrameClock clock(0.25, 2);
    auto tick = clock.advance(0.125);
    EXPECT_EQ(tick.alpha, .5);
    clock.setPaused(true);
    tick = clock.advance(10);
    EXPECT_EQ(tick.realTime, 10.125);
    EXPECT_EQ(tick.variableDelta, 0);
    EXPECT_EQ(tick.simulationTime, 0);
    EXPECT_EQ(tick.alpha, .5);
    clock.setTimeScale(2);
    clock.setPaused(false);
    EXPECT_EQ(clock.advance(1., true).fixedSteps, 0u);
    tick = clock.advance(.5);
    EXPECT_EQ(tick.fixedSteps, 2u);
    EXPECT_EQ(tick.variableDelta, .5);
    EXPECT_EQ(tick.simulationTime, .5);
    EXPECT_EQ(tick.droppedTime, .5);
    EXPECT_EQ(tick.realTime, 11.625);
    EXPECT_THROW(clock.setTimeScale(-1), std::invalid_argument);
    EXPECT_THROW(clock.setTimeScale(std::numeric_limits<double>::infinity()), std::invalid_argument);
}
} // namespace

TEST(ApplicationEvents, ReportsStartupAndRetainsOriginalExceptionDuringTeardown) {
    using namespace omg;
    Probe probe;
    probe.failure = 'U';
    Application app(probe);
    std::vector<ApplicationEvent> seen;
    auto subscription = app.events().subscribe(&seen, [&](auto event) {
        seen.push_back(event);
        if (event == ApplicationEvent::stopping)
            throw std::logic_error("observer error");
    });
    EXPECT_THROW(app.run(), std::runtime_error);
    EXPECT_EQ(seen, (std::vector{ApplicationEvent::initialized, ApplicationEvent::started,
                                 ApplicationEvent::stopping}));
    EXPECT_EQ(probe.trace.back(), 'X');
}

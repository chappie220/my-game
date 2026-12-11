#include "engine/core/event_dispatcher.hpp"
#include "engine/core/events.hpp"
#include "engine/input/input.hpp"
#include <gtest/gtest.h>

namespace {
using namespace omg;

TEST(Dispatch, ScopedSubscriptionsDuplicateOwnerAndDeferredPosts) {
    EventDispatcher<int> dispatcher;
    int first{}, second{};
    auto one = dispatcher.subscribe(&first, [&](const int &n) {
        first += n;
        if (n == 1) {
            dispatcher.post(10);
            dispatcher.dispatch();
        }
    });
    EXPECT_THROW(dispatcher.subscribe(&first, [](const int &) {}), std::logic_error);
    {
        auto two = dispatcher.subscribe(&second, [&](const int &n) { second += n; });
        dispatcher.post(1);
        dispatcher.dispatch();
        EXPECT_EQ(first, 1);
        EXPECT_EQ(second, 1);
    }
    dispatcher.dispatch();
    EXPECT_EQ(first, 11);
    EXPECT_EQ(second, 1);
}

TEST(Dispatch, RemoveAndReplaceDuringDelivery) {
    EventDispatcher<WindowEvent> bus;
    EventDispatcher<WindowEvent>::Subscription replaced;
    int oldCalls{}, newCalls{};
    auto first = bus.subscribe(&bus, [&](WindowEvent) {
        replaced.reset();
        replaced = bus.subscribe(&oldCalls, [&](WindowEvent) { ++newCalls; });
    });
    replaced = bus.subscribe(&oldCalls, [&](WindowEvent) { ++oldCalls; });
    bus.post(WindowEvent::resize);
    bus.dispatch();
    EXPECT_EQ(oldCalls, 0);
    EXPECT_EQ(newCalls, 0);
    first.reset();
    bus.post(WindowEvent::restore);
    bus.dispatch();
    EXPECT_EQ(newCalls, 1);
}

TEST(Dispatch, SubscriptionCanOutliveChannelAndReporterCanThrow) {
    EventDispatcher<RuntimeEvent>::Subscription token;
    {
        EventDispatcher<RuntimeEvent> bus;
        token = bus.subscribe(&token, [](RuntimeEvent) { throw std::runtime_error("observer"); });
        bus.post(RuntimeEvent::paused);
        EXPECT_THROW(bus.dispatch(), std::runtime_error);
        token.reset();
        bool delivered{};
        token = bus.subscribe(
            &token, [&](RuntimeEvent event) { delivered = event == RuntimeEvent::resumed; });
        bus.post(RuntimeEvent::resumed);
        bus.dispatch();
        EXPECT_TRUE(delivered);
    }
    token.reset();
}

TEST(Input, TapMotionWheelAndFrameBoundary) {
    InputState input;
    input.apply(ButtonEvent{Key::w, true});
    input.apply(ButtonEvent{Key::w, true});
    input.apply(ButtonEvent{Key::w, false});
    input.apply(ButtonEvent{MouseButton::left, true});
    input.apply(MotionEvent{12, 10, 2, 1, true});
    input.apply(MotionEvent{15, 14, 3, 4, false});
    input.apply(WheelEvent{-1, 2});
    input.apply(WheelEvent{0, 1});
    EXPECT_TRUE(input.button(Key::w).pressed);
    EXPECT_TRUE(input.button(Key::w).released);
    EXPECT_FALSE(input.button(Key::w).down);
    EXPECT_FLOAT_EQ(input.mousePosition().x, 15);
    EXPECT_FLOAT_EQ(input.mouseMotion().x, 5);
    EXPECT_FLOAT_EQ(input.dragX(), 2);
    EXPECT_FLOAT_EQ(input.mouseWheel().y, 3);
    input.beginFrame();
    EXPECT_FALSE(input.button(Key::w).released);
    EXPECT_FALSE(input.button(Key::w).pressed);
    EXPECT_TRUE(input.button(MouseButton::left).down);
    EXPECT_FLOAT_EQ(input.mousePosition().y, 14);
    EXPECT_FLOAT_EQ(input.mouseWheel().x, 0);
    EXPECT_FLOAT_EQ(input.mouseMotion().x, 0);
}

TEST(Input, FocusAndControllerReplacementClearHeldState) {
    InputState input;
    input.setGamepad(12);
    input.apply(ButtonEvent{Key::space, true});
    input.apply(ButtonEvent{MouseButton::left, true});
    input.apply(ButtonEvent{PadButton::south, true});
    input.apply(AxisEvent{PadAxis::leftX, 1});
    input.setFocus(false);
    for (Button source :
         {Button{Key::space}, Button{MouseButton::left}, Button{PadButton::south}}) {
        EXPECT_TRUE(input.button(source).released);
        EXPECT_FALSE(input.button(source).pressed);
        input.apply(ButtonEvent{source, true});
        EXPECT_FALSE(input.button(source).down);
    }
    EXPECT_FLOAT_EQ(input.axis(PadAxis::leftX), 0);
    input.setFocus(true);
    input.beginFrame();
    input.apply(ButtonEvent{PadButton::south, true});
    input.apply(AxisEvent{PadAxis::leftX, -.5f});
    input.setGamepad({});
    EXPECT_TRUE(input.button(PadButton::south).released);
    EXPECT_EQ(input.axis(PadAxis::leftX), 0);
    input.setGamepad(27);
    EXPECT_FALSE(input.button(PadButton::south).down);
    input.apply(ButtonEvent{PadButton::south, true});
    EXPECT_TRUE(input.button(PadButton::south).pressed);
}

TEST(Input, RebindActionWithoutPlatformTypes) {
    InputState input;
    InputMapping map;
    map.bind("travel", {{Button{Key::up}}, {Button{Key::down}, -1}});
    input.apply(ButtonEvent{Key::up, true});
    EXPECT_EQ(map.value("travel", input), 1);
    map.bind("travel", {{PadAxis::rightX, -1}, {Button{MouseButton::back}}});
    EXPECT_FALSE(map.matches("travel", Key::up));
    EXPECT_TRUE(map.matches("travel", MouseButton::back));
    EXPECT_EQ(map.value("travel", input), 0);
    input.setGamepad(1);
    input.apply(AxisEvent{PadAxis::rightX, .05f});
    EXPECT_EQ(map.value("travel", input), 0);
    input.apply(AxisEvent{PadAxis::rightX, .5f});
    EXPECT_EQ(map.value("travel", input), -.5f);
}
} // namespace

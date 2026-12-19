#pragma once
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace omg {
// Physical keys use USB HID keyboard usage IDs. Other usages through 511 can also be bound.
enum class Key : std::uint16_t {
    a = 4,
    c = 6,
    d = 7,
    e = 8,
    f = 9,
    g = 10,
    h = 11,
    j = 13,
    l = 15,
    o = 18,
    r = 21,
    s = 22,
    v = 25,
    w = 26,
    x = 27,
    enter = 40,
    escape = 41,
    backspace = 42,
    tab = 43,
    space = 44,
    leftBracket = 47,
    rightBracket = 48,
    f2 = 59,
    f5 = 62,
    right = 79,
    left = 80,
    down = 81,
    up = 82,
    leftCtrl = 224,
    leftShift = 225,
    rightShift = 229
};
enum class MouseButton : unsigned { left = 1, middle, right, back, forward };
enum class PadButton : unsigned {
    south,
    east,
    west,
    north,
    back,
    guide,
    start,
    leftStick,
    rightStick,
    leftShoulder,
    rightShoulder,
    up,
    down,
    left,
    right,
    misc1,
    rightPaddle1,
    leftPaddle1,
    rightPaddle2,
    leftPaddle2,
    touchpad,
    misc2,
    misc3,
    misc4,
    misc5,
    misc6,
    count
};
enum class PadAxis : unsigned { leftX, leftY, rightX, rightY, leftTrigger, rightTrigger, count };
using Button = std::variant<Key, MouseButton, PadButton>;
struct ButtonEvent {
    Button button;
    bool down;
};
struct AxisEvent {
    PadAxis axis;
    float value;
};
struct MotionEvent {
    float x, y, dx, dy;
    bool leftDrag;
};
struct WheelEvent {
    float x, y;
};
using InputEvent = std::variant<ButtonEvent, AxisEvent, MotionEvent, WheelEvent>;
struct ButtonState {
    bool down{}, pressed{}, released{};
};
struct Point2 {
    float x{}, y{};
};

// A poll is one input frame. Both edges can be set for a tap in a single frame.
class InputState {
  public:
    void beginFrame() noexcept {
        pressed_.reset();
        released_.reset();
        relative_ = wheel_ = {};
        dragX_ = 0;
    }
    void setFocus(bool focused) noexcept {
        focused_ = focused;
        if (!focused) {
            released_ |= down_;
            pressed_.reset();
            down_.reset();
            axes_.fill(0);
            wheel_ = relative_ = {};
            dragX_ = 0;
        }
    }
    void setGamepad(std::optional<std::uint32_t> id) noexcept {
        if (id == gamepad_)
            return;
        for (unsigned i = 0; i < unsigned(PadButton::count); ++i) {
            const auto n = padBase + i;
            released_[n] = released_[n] || down_[n];
            pressed_[n] = down_[n] = false;
        }
        axes_.fill(0);
        gamepad_ = id;
    }
    std::optional<std::uint32_t> gamepad() const noexcept { return gamepad_; }
    bool focused() const noexcept { return focused_; }
    void apply(const InputEvent &event) {
        if (focused_)
            std::visit([this](auto value) { update(value); }, event);
    }
    ButtonState button(Button physical) const noexcept {
        const auto n = index(physical);
        if (!n)
            return {};
        return {down_[*n], pressed_[*n], released_[*n]};
    }
    float axis(PadAxis axis) const noexcept {
        return unsigned(axis) < axes_.size() ? axes_[unsigned(axis)] : 0;
    }
    Point2 mousePosition() const noexcept { return position_; }
    Point2 mouseMotion() const noexcept { return relative_; }
    Point2 mouseWheel() const noexcept { return wheel_; }
    float dragX() const noexcept { return dragX_; }

  private:
    static constexpr unsigned mouseBase = 512, padBase = mouseBase + 5;
    static std::optional<unsigned> index(Button physical) noexcept {
        if (auto key = std::get_if<Key>(&physical);
            key && unsigned(*key) > 0 && unsigned(*key) < mouseBase)
            return unsigned(*key);
        if (auto mouse = std::get_if<MouseButton>(&physical);
            mouse && unsigned(*mouse) >= 1 && unsigned(*mouse) <= 5)
            return mouseBase + unsigned(*mouse) - 1;
        if (auto pad = std::get_if<PadButton>(&physical);
            pad && unsigned(*pad) < unsigned(PadButton::count))
            return padBase + unsigned(*pad);
        return {};
    }
    void update(ButtonEvent event) noexcept {
        const auto n = index(event.button);
        if (!n || (std::holds_alternative<PadButton>(event.button) && !gamepad_) ||
            down_[*n] == event.down)
            return;
        down_[*n] = event.down;
        (event.down ? pressed_ : released_).set(*n);
    }
    void update(AxisEvent event) noexcept {
        if (gamepad_ && unsigned(event.axis) < axes_.size() && std::isfinite(event.value))
            axes_[unsigned(event.axis)] = std::clamp(event.value, -1.f, 1.f);
    }
    void update(MotionEvent event) noexcept {
        position_ = {event.x, event.y};
        relative_.x += event.dx;
        relative_.y += event.dy;
        if (event.leftDrag)
            dragX_ += event.dx;
    }
    void update(WheelEvent event) noexcept {
        wheel_.x += event.x;
        wheel_.y += event.y;
    }
    std::bitset<padBase + unsigned(PadButton::count)> down_, pressed_, released_;
    std::array<float, unsigned(PadAxis::count)> axes_{};
    Point2 position_, relative_, wheel_;
    float dragX_{};
    bool focused_{true};
    std::optional<std::uint32_t> gamepad_;
};

struct Binding {
    std::variant<Button, PadAxis> source;
    float scale{1};
};
class InputMapping {
  public:
    void bind(std::string action, std::vector<Binding> bindings) {
        actions_.insert_or_assign(std::move(action), std::move(bindings));
    }
    float value(std::string_view action, const InputState &input) const {
        auto iter = actions_.find(action);
        if (iter == actions_.end())
            return 0;
        float total{};
        for (const auto &binding : iter->second) {
            if (auto button = std::get_if<Button>(&binding.source))
                total += binding.scale * input.button(*button).down;
            else {
                const float axis = input.axis(std::get<PadAxis>(binding.source));
                if (std::abs(axis) > .18f)
                    total += binding.scale * axis;
            }
        }
        return std::clamp(total, -1.f, 1.f);
    }
    bool matches(std::string_view action, const Button &source) const {
        auto iter = actions_.find(action);
        return iter != actions_.end() &&
               std::ranges::any_of(iter->second, [&](const Binding &binding) {
                   const auto button = std::get_if<Button>(&binding.source);
                   return button && *button == source;
               });
    }

  private:
    std::map<std::string, std::vector<Binding>, std::less<>> actions_;
};
} // namespace omg

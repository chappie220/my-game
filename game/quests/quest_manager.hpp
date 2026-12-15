#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace omg::quests {
enum class Quest : std::uint8_t { Coffee, Office, Drive };
enum class Target : std::uint8_t {
    CafeCounter, ApartmentDoor, OfficeElevator, OfficeMeeting,
    CoastMarker1, CoastMarker2, CoastMarker3, ResidenceParking
};
enum class Action : std::uint8_t { Interact, ElevatorArrived, EnterRoom, DriveThrough, Park };
enum class Result : std::uint8_t { Ignored, Advanced, Completed };

struct Event {
    Action action;
    Target target;
};

struct Objective {
    Target target;
    Action action;
    std::string_view label;
};

struct Snapshot {
    std::uint8_t active{};
    std::array<std::uint8_t, 3> steps{};
    constexpr bool operator==(const Snapshot&) const = default;
};

inline constexpr std::array quest_names{
    std::string_view{"Morning Coffee Run"}, std::string_view{"Tower Check-In"},
    std::string_view{"Coastal Drive"}
};
inline constexpr std::array coffee{
    Objective{Target::CafeCounter, Action::Interact, "Collect coffee at the cafe counter"},
    Objective{Target::ApartmentDoor, Action::Interact, "Deliver to the apartment door"}
};
inline constexpr std::array office{
    Objective{Target::OfficeElevator, Action::ElevatorArrived, "Take the elevator to the inspection floor"},
    Objective{Target::OfficeMeeting, Action::EnterRoom, "Enter the designated meeting room"}
};
inline constexpr std::array drive{
    Objective{Target::CoastMarker1, Action::DriveThrough, "Drive through coastal checkpoint 1"},
    Objective{Target::CoastMarker2, Action::DriveThrough, "Drive through coastal checkpoint 2"},
    Objective{Target::CoastMarker3, Action::DriveThrough, "Drive through coastal checkpoint 3"},
    Objective{Target::ResidenceParking, Action::Park, "Park at the hillside residence"}
};
inline constexpr std::array counts{coffee.size(), office.size(), drive.size()};

class QuestManager {
    Snapshot state_{};

public:
    constexpr Quest active() const noexcept { return static_cast<Quest>(state_.active); }
    constexpr std::string_view name() const noexcept { return quest_names[state_.active]; }
    constexpr Snapshot snapshot() const noexcept { return state_; }

    // Validate before committing; a failed restore changes nothing.
    constexpr bool restore(Snapshot next) noexcept {
        if (next.active >= counts.size()) return false;
        for (std::size_t i = 0; i < counts.size(); ++i)
            if (next.steps[i] > counts[i]) return false;
        state_ = next;
        return true;
    }

    constexpr bool select(Quest quest) noexcept {
        const auto i = static_cast<std::uint8_t>(quest);
        if (i >= counts.size()) return false;
        state_.active = i;
        return true;
    }
    constexpr void cycle() noexcept {
        state_.active = static_cast<std::uint8_t>((state_.active + 1u) % counts.size());
    }
    constexpr bool complete(Quest quest) const noexcept {
        const auto i = static_cast<std::uint8_t>(quest);
        return i < counts.size() && state_.steps[i] == counts[i];
    }
    constexpr std::optional<Objective> objective() const noexcept {
        const auto step = state_.steps[state_.active];
        if (step == counts[state_.active]) return std::nullopt;
        switch (active()) {
        case Quest::Coffee: return coffee[step];
        case Quest::Office: return office[step];
        case Quest::Drive: return drive[step];
        }
        return std::nullopt;
    }

    // Call only after the domain action is confirmed (correct floor/door, within
    // interaction reach, active driver or fully parked). An input may be consumed
    // by one quest transition; replays of earlier steps are harmless.
    constexpr Result advance(Event event) noexcept {
        const auto expected = objective();
        if (!expected || expected->action != event.action || expected->target != event.target)
            return Result::Ignored;
        ++state_.steps[state_.active];
        return complete(active()) ? Result::Completed : Result::Advanced;
    }
};
}  // namespace omg::quests

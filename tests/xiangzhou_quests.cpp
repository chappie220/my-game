#include "game/quests/quest_manager.hpp"

using namespace omg::quests;

constexpr bool verify() {
    QuestManager q;
    if (q.advance({Action::Interact, Target::ApartmentDoor}) != Result::Ignored ||
        q.advance({Action::Interact, Target::CafeCounter}) != Result::Advanced) return false;
    if (!q.select(Quest::Office) ||
        q.advance({Action::EnterRoom, Target::OfficeMeeting}) != Result::Ignored ||
        q.advance({Action::ElevatorArrived, Target::OfficeElevator}) != Result::Advanced ||
        q.advance({Action::EnterRoom, Target::OfficeMeeting}) != Result::Completed) return false;
    q.cycle();
    if (q.active() != Quest::Drive ||
        q.advance({Action::DriveThrough, Target::CoastMarker2}) != Result::Ignored ||
        q.advance({Action::DriveThrough, Target::CoastMarker1}) != Result::Advanced ||
        q.advance({Action::DriveThrough, Target::CoastMarker2}) != Result::Advanced ||
        q.advance({Action::DriveThrough, Target::CoastMarker3}) != Result::Advanced ||
        q.advance({Action::Interact, Target::ResidenceParking}) != Result::Ignored ||
        q.advance({Action::Park, Target::ResidenceParking}) != Result::Completed) return false;
    const auto saved = q.snapshot();
    QuestManager restored;
    if (!restored.restore(saved) || restored.snapshot() != saved ||
        restored.restore({4,{0,0,0}}) || restored.restore({0,{3,0,0}}) ||
        restored.snapshot() != saved) return false;
    restored.cycle();
    return restored.active() == Quest::Coffee &&
           restored.advance({Action::Interact, Target::CafeCounter}) == Result::Ignored &&
           restored.advance({Action::Interact, Target::ApartmentDoor}) == Result::Completed &&
           !restored.objective() &&
           restored.advance({Action::Interact, Target::ApartmentDoor}) == Result::Ignored;
}

static_assert(verify());
int main() { return verify() ? 0 : 1; }

#include "engine/transport/passenger.hpp"
#include "engine/transport/metro.hpp"
namespace omg::transport {
using namespace employment;
Id Mobility::elapsed(Service s, Id tick) const {
  return tick - (s == Service::B2   ? delay2
                 : s == Service::B3 ? delay3
                                    : delayM);
}
Boarding admission(const Line &l, const Trip &t, bool blocked) {
  if (!t.boarding())
    return Boarding::Closed;
  if (t.load >= l.capacity)
    return Boarding::Full;
  return blocked ? Boarding::Obstructed : Boarding::Open;
}
bool interior(const Attachment &a) {
  auto p = a.local;
  if (a.line != Service::Metro)
    return a.car == 0 && p.z == floorZ && cabinClear(Point(p));
  return (a.car == 1 || a.car == -1) && p.z == 0 && a.car * p.x < 7.18 &&
         a.car * p.x >= -coach &&
         (std::abs(p.y) < .52 ||
          (std::abs(std::abs(p.x) - 4) < .51 && std::abs(p.y) < 1.27));
}
void Duty::begin(Employment &j, Service s, unsigned leg) {
  if ((s != Service::Metro && s != Service::B2 && s != Service::B3) ||
      (leg != 0 && leg != 2))
    throw std::logic_error("driver must sign on at terminal");
  if (!j.switchTo(s == Service::Metro ? Occupation::MetroDriver
                                      : Occupation::BusDriver))
    throw std::logic_error("unfinished order at sign on");
  j.claim(10000);
  *this = {s, leg, 0, false};
}
void Duty::relieve(Employment &j) {
  dispatched = false;
  j.task.pauses |= bit(PauseReason::Manual);
}
std::string_view Duty::confirm(Employment &j, const Trip &t) {
  using enum Stage;
  auto &task = j.task;
  if (!task.active())
    return "NO DUTY";
  if (task.pauses)
    return "J RESUME AT LAST STOP";
  if (!t.boarding())
    return "WAIT FOR PLATFORM";
  unsigned next = (start + legs) % 4;
  if (dispatched) {
    if (t.leg != (next + 1) % 4)
      return "NOT AT NEXT STOP";
    ++legs;
    dispatched = false;
    if (legs == 2) {
      j.advance(AwaitingInspection);
      j.accept(10000);
      return "RUN ACCEPTED";
    }
    return "STOP VERIFIED / E DISPATCH";
  }
  if (t.leg != next)
    return "WAIT FOR ASSIGNED LEG";
  if (!legs && task.stage == Claimed) {
    j.advance(Reserved);
    j.advance(Clamped);
    j.advance(Running);
  }
  dispatched = true;
  return "DEPARTURE AUTHORIZED";
}
} // namespace omg::transport

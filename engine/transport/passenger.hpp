#pragma once
#include "engine/employment/tasks.hpp"
#include "engine/transport/timetable.hpp"
namespace omg::transport {
struct Attachment {
  Service line{Service::B1}; // B1 has its original crossing and seating record.
  unsigned vehicle{};
  int car{};
  V local{};
  bool aboard() const { return line != Service::B1; }
  bool operator==(const Attachment &) const = default;
};
struct Duty {
  Service line{Service::B1};
  unsigned start{}, legs{};
  bool dispatched{};
  void begin(employment::Employment &, Service, unsigned);
  void relieve(employment::Employment &);
  std::string_view confirm(employment::Employment &, const Trip &);
  bool operator==(const Duty &) const = default;
};
struct Mobility {
  Attachment ride;
  Duty duty;
  Id delay2{}, delay3{}, delayM{};
  unsigned card{10000}, transfers{};
  bool paid{};
  Id elapsed(Service, Id tick) const;
  bool operator==(const Mobility &) const = default;
};
enum class Boarding { Open, Closed, Full, Obstructed };
Boarding admission(const Line &, const Trip &, bool blocked);
bool interior(const Attachment &);
} // namespace omg::transport

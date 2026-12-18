#include "engine/employment/tasks.hpp"
namespace omg::employment {
bool Employment::switchTo(Occupation next) {
  if (task.active())
    return false;
  occupation = next;
  return true;
}
economy::Quote Employment::offer(unsigned difficulty) const {
  return {trade(occupation).base, difficulty,
          careers[unsigned(occupation)].skill()};
}
void Employment::advance(Stage next) {
  auto current = task.stage;
  if (!((current == Stage::Claimed && next == Stage::Reserved) ||
        ((current == Stage::Reserved || current == Stage::Rework) &&
         next == Stage::Clamped) ||
        (current == Stage::Clamped && next == Stage::Running) ||
        (current == Stage::Running && next == Stage::AwaitingInspection) ||
        (task.active() && next == Stage::Abandoned)))
    throw std::logic_error("invalid employment transition");
  task.stage = next;
}
void Employment::reject() {
  if (task.stage != Stage::AwaitingInspection || task.pauses)
    throw std::logic_error("invalid inspection");
  if (task.retries == UINT32_MAX)
    throw std::overflow_error("rework count");
  ++task.retries;
  task.stage = Stage::Rework;
}
void Employment::claim(unsigned difficulty) {
  if (task.active() || occupation == Occupation::BusDriver)
    throw std::logic_error("invalid operator claim");
  if (nextSequence == UINT64_MAX)
    throw std::overflow_error("task sequence exhausted");
  task = {nextSequence, 1, offer(difficulty), Stage::Claimed};
  task.owner = occupation;
  ++nextSequence;
}
const economy::Receipt &Employment::accept(unsigned quality) {
  if (task.stage == Stage::Settled)
    return ledger.entries().at(key());
  if (task.stage != Stage::AwaitingInspection || task.pauses || !quality)
    throw std::logic_error("unapproved unit");
  if (ledger.entries().contains(key()))
    throw std::logic_error("active task already paid");
  auto &c = careers[unsigned(occupation)];
  if (c.qualified == UINT64_MAX || c.xp > UINT64_MAX - 10)
    throw std::overflow_error("career overflow");
  auto accepted = task;
  accepted.stage = Stage::Accepted;
  accepted.quality = quality;
  const auto &receipt =
      ledger.post(key(), economy::piecework(accepted.quote, quality));
  ++c.qualified;
  c.xp += 10;
  accepted.stage = Stage::Settled;
  task = accepted;
  return receipt;
}
} // namespace omg::employment

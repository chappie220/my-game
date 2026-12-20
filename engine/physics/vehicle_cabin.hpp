#pragma once
#include "engine/physics/vehicle_controller.hpp"

namespace omg::physics::vehicle::detail {
CabinSpec makeCabin(const VehicleSpec &);
void validateCabin(const CabinSpec &);

// Fixed geometry and borrowed riders live in COM coordinates. A rider remains
// owned by the caller, whose address must remain stable until leave().
class Cabin {
  public:
    explicit Cabin(const CabinSpec &);
    CabinStatus enter(CharacterCoupling &, const rigid::LocalGrid &);
    CabinStatus leave(CharacterCoupling &, const rigid::LocalGrid &, const rigid::World &,
                      const rigid::StaticView *);
    CabinStatus input(CharacterCoupling &, LocomotionInput);
    bool occupied() const;
    bool contains(BodyId) const;
    Coverage trial(const rigid::LocalGrid &, glm::vec3 worldGravity);
    void commit();
    void freeze();

  private:
    struct Rider {
        CharacterCoupling *person{};
        LocomotionInput input{};
        std::optional<CharacterCoupling> next;
        CabinStatus result = CabinStatus::accepted, trialResult = CabinStatus::accepted;
    };
    CabinSpec spec_;
    rigid::StaticTable geometry_;
    rigid::World local_{1, {8, 16, 48, 4}};
    LocomotionEnvironment environment_;
    std::array<Rider, maxSeats> riders_{};
};
} // namespace omg::physics::vehicle::detail

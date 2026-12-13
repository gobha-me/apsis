#include <limits>
#include <optional>

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include "pilot_year.hpp"

namespace apsis::spike {

class ApsisPilot : public godot::RefCounted {
    GDCLASS(ApsisPilot, godot::RefCounted)

public:
    bool start_pilot(int64_t seed) {
        if (seed < 0 || seed > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        state_ = spike::start_pilot(static_cast<uint32_t>(seed));
        return true;
    }

    void advance_day() {
        if (state_) {
            world::tick(*state_);
        }
    }

    bool queue_flight(int64_t destination, bool push) {
        if (!can_plan_to(destination)) {
            return false;
        }
        world::submit(*state_, Action{world::A_FLY, {destination, -1, 0, push}});
        return true;
    }

    godot::Dictionary plan_to(int64_t destination, bool push) const {
        if (!can_plan_to(destination)) {
            return {};
        }
        const auto& pilot = state_->pl;
        const auto range = world::rEffPm(*state_, pilot.ship);
        const auto routes = world::routesFrom(*state_, pilot.at, range, push, pilot.dh);
        const auto plan =
            world::planOf(*state_, routes, pilot.at, static_cast<int>(destination), range, pilot.dh);
        if (!plan.ok) {
            return {};
        }
        godot::Dictionary result;
        result["legs"] = static_cast<int64_t>(plan.legs.size());
        result["days"] = plan.days;
        result["risk_per_mille"] = plan.riskPm;
        return result;
    }

    godot::Dictionary snapshot() const {
        if (!state_) {
            return {};
        }
        const auto& pilot = state_->pl;
        godot::Dictionary result;
        result["day"] = state_->day;
        result["station"] = pilot.at;
        result["system"] = pilot.sys;
        result["station_count"] = static_cast<int64_t>(state_->S.size());
        result["ready"] = world::ready(*state_);
        result["trip_active"] = pilot.trip.active != 0;
        result["trip_destination"] = pilot.trip.dest;
        result["leg_due"] = pilot.trip.legDue;
        result["legs_flown"] = pilot.n.legs;
        result["wallet"] = pilot.wallet;
        result["fuel"] = pilot.fuel;
        return result;
    }

    godot::String state_digest() const {
        return state_ ? godot::String(spike::state_digest(*state_).c_str()) : godot::String{};
    }

    godot::String run_pilot_year() {
        if (state_) {
            spike::run_pilot_year(*state_);
        }
        return state_digest();
    }

protected:
    static void _bind_methods() {
        using godot::ClassDB;
        ClassDB::bind_method(godot::D_METHOD("start_pilot", "seed"), &ApsisPilot::start_pilot,
                             DEFVAL(kReferenceSeed));
        ClassDB::bind_method(godot::D_METHOD("advance_day"), &ApsisPilot::advance_day);
        ClassDB::bind_method(godot::D_METHOD("queue_flight", "destination", "push"),
                             &ApsisPilot::queue_flight);
        ClassDB::bind_method(godot::D_METHOD("plan_to", "destination", "push"), &ApsisPilot::plan_to);
        ClassDB::bind_method(godot::D_METHOD("snapshot"), &ApsisPilot::snapshot);
        ClassDB::bind_method(godot::D_METHOD("state_digest"), &ApsisPilot::state_digest);
        ClassDB::bind_method(godot::D_METHOD("run_pilot_year"), &ApsisPilot::run_pilot_year);
    }

private:
    bool can_plan_to(int64_t destination) const {
        return state_ && world::ready(*state_) && destination >= 0 &&
               destination < static_cast<int64_t>(state_->S.size()) && destination != state_->pl.at;
    }

    std::optional<world::World> state_;
};

void initialize(godot::ModuleInitializationLevel level) {
    if (level == godot::MODULE_INITIALIZATION_LEVEL_SCENE) {
        GDREGISTER_CLASS(ApsisPilot);
    }
}

void uninitialize(godot::ModuleInitializationLevel) {}

} // namespace apsis::spike

extern "C" GDExtensionBool GDE_EXPORT
apsis_library_init(GDExtensionInterfaceGetProcAddress get_proc_address,
                   GDExtensionClassLibraryPtr library, GDExtensionInitialization* initialization) {
    godot::GDExtensionBinding::InitObject init(get_proc_address, library, initialization);
    init.register_initializer(apsis::spike::initialize);
    init.register_terminator(apsis::spike::uninitialize);
    init.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
    return init.init();
}

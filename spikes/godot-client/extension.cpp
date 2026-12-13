#include <limits>
#include <optional>
#include <utility>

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

    godot::String advance_day() {
        if (!state_) {
            return "no_state";
        }
        const bool flight_queued = !state_->inbox.pending.empty();
        const auto trips_before = state_->pl.n.trips;
        world::tick(*state_);
        if (!flight_queued) {
            return "idle";
        }
        // The core increments this on departure, even if the trip ends during the same tick.
        return state_->pl.n.trips > trips_before ? "accepted" : "rejected";
    }

    godot::String queue_flight(int64_t destination, bool push) {
        if (const char* error = flight_input_error(destination)) {
            return error;
        }
        if (!state_->inbox.pending.empty()) {
            return "already_queued";
        }
        world::submit(*state_, Action{world::A_FLY, {destination, -1, 0, push}});
        return "queued";
    }

    godot::Dictionary plan_to(int64_t destination, bool push) const {
        godot::Dictionary result;
        if (const char* error = flight_input_error(destination)) {
            result["status"] = error;
            return result;
        }
        const auto& pilot = state_->pl;
        const auto range = world::rEffPm(*state_, pilot.ship);
        const auto routes = world::routesFrom(*state_, pilot.at, range, push, pilot.dh);
        const auto plan =
            world::planOf(*state_, routes, pilot.at, static_cast<int>(destination), range, pilot.dh);
        if (!plan.ok) {
            result["status"] = "no_route";
            return result;
        }
        result["status"] = "ok";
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
        if (!state_ || !state_->inbox.pending.empty()) {
            return {};
        }
        spike::run_pilot_year(*state_);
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
    const char* flight_input_error(int64_t destination) const {
        if (!state_) {
            return "no_state";
        }
        if (!std::in_range<int>(destination) || destination < 0 ||
            static_cast<size_t>(destination) >= state_->S.size()) {
            return "invalid_destination";
        }
        if (destination == state_->pl.at) {
            return "same_station";
        }
        if (!world::ready(*state_)) {
            return "not_ready";
        }
        return nullptr;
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

#include <iostream>

#include "pilot_year.hpp"

namespace {

using namespace apsis;
using namespace apsis::spike;
using namespace apsis::world;

Plan preview(const World& state, int destination, bool push) {
    const auto& pilot = state.pl;
    const auto range = rEffPm(state, pilot.ship);
    const auto routes = routesFrom(state, pilot.at, range, push, pilot.dh);
    return planOf(state, routes, pilot.at, destination, range, pilot.dh);
}

void trace_snapshot(const char* phase, const World& state) {
    const auto& pilot = state.pl;
    std::cout << "parity " << phase << ' ' << state.day << ' ' << pilot.at << ' ' << pilot.sys
              << ' ' << state.S.size() << ' ' << ready(state) << ' ' << (pilot.trip.active != 0)
              << ' ' << pilot.trip.dest << ' ' << pilot.trip.legDue << ' ' << pilot.n.legs
              << ' ' << pilot.wallet << ' ' << pilot.fuel << ' ' << state_digest(state) << '\n';
}

bool fly_to(World& state, int destination, bool push) {
    const auto plan = preview(state, destination, push);
    if (!plan.ok) {
        return false;
    }
    std::cout << "parity plan " << destination << ' ' << plan.legs.size() << ' '
              << plan.days << ' ' << plan.riskPm << '\n';
    const auto trips_before = state.pl.n.trips;
    submit(state, Action{A_FLY, {destination, -1, 0, push}});
    tick(state);
    if (state.pl.n.trips != trips_before + 1 || (push && !state.pl.trip.active)) {
        return false;
    }
    trace_snapshot("first_tick", state);
    for (int days = 1; days < kDaysPerYear && !ready(state); ++days) {
        tick(state);
    }
    if (!ready(state) || state.pl.at != destination) {
        return false;
    }
    trace_snapshot("arrival", state);
    return true;
}

bool run_flight_fixture(World& state) {
    if (!ready(state) || state.pl.at != 0) {
        return false;
    }
    trace_snapshot("start", state);
    if (!fly_to(state, 4, false) || !fly_to(state, 0, false)) {
        return false;
    }

    constexpr int push_destination = 2;
    if (preview(state, push_destination, false).ok) {
        return false;
    }
    const auto trips_before = state.pl.n.trips;
    submit(state, Action{A_FLY, {push_destination, -1, 0, false}});
    tick(state);
    if (state.pl.n.trips != trips_before || !ready(state) || state.pl.at != 0) {
        return false;
    }
    trace_snapshot("rejected", state);
    return fly_to(state, push_destination, true);
}

} // namespace

int main() {
    auto flight = apsis::spike::start_pilot(apsis::spike::kReferenceSeed);
    if (!run_flight_fixture(flight)) {
        std::cerr << "Native flight fixture failed\n";
        return 1;
    }
    auto state = apsis::spike::start_pilot(apsis::spike::kReferenceSeed);
    apsis::spike::run_pilot_year(state);
    std::cout << "native digest " << apsis::spike::state_digest(state) << '\n';
}

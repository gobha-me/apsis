#include <iostream>

#include "pilot_year.hpp"

int main() {
    auto state = apsis::spike::start_pilot(apsis::spike::kReferenceSeed);
    apsis::spike::run_pilot_year(state);
    std::cout << "native digest " << apsis::spike::state_digest(state) << '\n';
}

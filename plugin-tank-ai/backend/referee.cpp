// Stateless bridge: the stored position is the tournament's portable wire format.
#include "tank.hpp"
#include <cstring>

#ifdef _WIN32
#define EXPORT extern "C" __declspec(dllexport)
#else
#define EXPORT extern "C"
#endif

EXPORT int referee(unsigned seed, const char* position, const char* allies,
                   const char* rivals, char* buffer, size_t capacity) noexcept {
    try {
        tank::State state;
        tank::EventLog events;
        if (!position) {
            state = tank::make_game(seed);
        } else {
            if (!tank::from_text(position, state)) return -1;
            tank::Orders first, second;
            if (!tank::parse_orders(allies, state, first) ||
                !tank::parse_orders(rivals, state, second)) return -2;
            tank::step(state, first, second, &events);
        }
        std::string result = tank::to_text(state);
        for (const auto& event : events.list) {
            result += tank::event_text(event) + "\n";
        }
        if (result.size() >= capacity) return -3;
        std::memcpy(buffer, result.c_str(), result.size() + 1);
        return 0;
    } catch (...) {
        return -4;
    }
}

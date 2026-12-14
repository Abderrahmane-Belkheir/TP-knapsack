#include <cstdint>
#include <queue>
#include <stdexcept>

#include "knapsack.h"

namespace {

struct State {
    long long weight;
    long long value;
    std::uint64_t taken;
};

}

Result bfs(const Instance& in) {
    const std::size_t n = in.items.size();
    if (n > 64) throw std::length_error("bfs supports at most 64 items");

    std::queue<State> states;
    states.push({0, 0, 0});
    State best{0, 0, 0};

    for (std::size_t i = 0; i < n; ++i) {
        const Item& item = in.items[i];

        for (std::size_t left = states.size(); left > 0; --left) {
            const State current = states.front();
            states.pop();
            states.push(current);

            if (current.weight + item.weight <= in.capacity) {
                const State next{current.weight + item.weight,
                                 current.value + item.value,
                                 current.taken | (std::uint64_t{1} << i)};
                states.push(next);
                if (next.value > best.value) best = next;
            }
        }
    }

    Result res{static_cast<double>(best.value), {}};
    for (std::size_t i = 0; i < n; ++i) {
        if (best.taken & (std::uint64_t{1} << i)) res.picks.push_back({in.items[i].id, 1.0});
    }
    return res;
}

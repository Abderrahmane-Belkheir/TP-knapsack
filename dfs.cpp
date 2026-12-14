#include "knapsack.h"
#include <vector>
#include <functional>
#include <algorithm>
#include <cstddef>
Result dfsRecursive(const Instance& in) {
    int n = in.items.size();

    long long bestValue = 0;
    std::vector<int> current(n, 0);
    std::vector<int> best(n, 0);

    std::function<void(int, long long, long long)> dfs =
        [&](int i, long long weight, long long value) {

            if (i == n) {
                if (value > bestValue) {
                    bestValue = value;
                    best = current;
                }
                return;
            }

            // Choice 1: Do not take the item
            current[i] = 0;
            dfs(i + 1, weight, value);

            // Choice 2: Take the item if capacity allows
            if (in.items[i].weight <= in.capacity - weight) {
                current[i] = 1;
                dfs(i + 1,
                    weight + in.items[i].weight,
                    value + in.items[i].value);
            }

            current[i] = 0;
        };

    dfs(0, 0, 0);

    Result res;
    res.value = static_cast<double>(bestValue);

    for (int i = 0; i < n; ++i) {
        if (best[i] == 1) {
            res.picks.push_back({in.items[i].id, 1.0});
        }
    }

    return res;
}
Result dfsIterative(const Instance& in) {
    struct State {
        std::size_t index;
        long long weight;
        long long value;
        std::vector<int> chosen;
    };

    std::vector<State> stack;
    stack.push_back({0, 0, 0, {}});

    long long bestValue = 0;
    std::vector<int> best;

    while (!stack.empty()) {
        State current = stack.back();
        stack.pop_back();

        if (current.index == in.items.size()) {
            if (current.value > bestValue) {
                bestValue = current.value;
                best = current.chosen;
            }
            continue;
        }

        const Item& item = in.items[current.index];

        // Choice 1: Do not take the item
        stack.push_back({
            current.index + 1,
            current.weight,
            current.value,
            current.chosen
        });

        // Choice 2: Take the item if capacity allows
        if (item.weight <= in.capacity - current.weight) {
            State next = current;
            next.index++;
            next.weight += item.weight;
            next.value += item.value;
            next.chosen.push_back(item.id);

            stack.push_back(next);
        }
    }

    Result res;
    res.value = static_cast<double>(bestValue);

    for (int id : best) {
        res.picks.push_back({id, 1.0});
    }

    return res;
}
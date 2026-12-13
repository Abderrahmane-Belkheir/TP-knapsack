#include <algorithm>
#include <vector>

#include "knapsack.h"

static Result fillInOrder(const std::vector<Item>& items, long long capacity) {
    Result res{0.0, {}};
    long long remaining = capacity;

    for (const Item& it : items) {
        if (remaining <= 0) break;

        if (it.weight <= remaining) {
            res.picks.push_back({it.id, 1.0});
            res.value += static_cast<double>(it.value);
            remaining -= it.weight;
        } else {
            double fraction = static_cast<double>(remaining) / static_cast<double>(it.weight);
            res.picks.push_back({it.id, fraction});
            res.value += fraction * static_cast<double>(it.value);
            remaining = 0;
        }
    }
    return res;
}

Result greedyByValue(const Instance& in) {
    std::vector<Item> items = in.items;
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.value != b.value) return a.value > b.value;
        if (a.weight != b.weight) return a.weight < b.weight;
        return a.id < b.id;
    });
    return fillInOrder(items, in.capacity);
}

Result greedyByWeight(const Instance& in) {
    std::vector<Item> items = in.items;
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.weight != b.weight) return a.weight < b.weight;
        if (a.value != b.value) return a.value > b.value;
        return a.id < b.id;
    });
    return fillInOrder(items, in.capacity);
}

Result greedyByRatio(const Instance& in) {
    std::vector<Item> items = in.items;
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        long long left = a.value * b.weight;
        long long right = b.value * a.weight;
        if (left != right) return left > right;
        return a.id < b.id;
    });
    return fillInOrder(items, in.capacity);
}

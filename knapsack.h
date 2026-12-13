#ifndef KNAPSACK_H
#define KNAPSACK_H

#include <string>
#include <vector>

struct Item {
    int id;              // position in the dataset, starting at 0
    long long value;
    long long weight;
};

struct Instance {
    std::vector<Item> items;
    long long capacity;
};

struct Pick {
    int id;
    double fraction;     // always 1.0 for 0/1 knapsack
};

struct Result {
    double value;
    std::vector<Pick> picks;
};

// loader.cpp
Instance loadInstance(const std::string& path);

// dfs.cpp
Result dfsRecursive(const Instance& in);
Result dfsIterative(const Instance& in);

// bfs.cpp
Result bfs(const Instance& in);

// dp.cpp
Result dpTopDown(const Instance& in);
Result dpBottomUp(const Instance& in);

// greedy.cpp
Result greedyByValue(const Instance& in);
Result greedyByWeight(const Instance& in);
Result greedyByRatio(const Instance& in);

#endif

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "knapsack.h"

std::vector<Instance> loadInstances(const std::string& folder) {
    const std::string tag = std::filesystem::path(folder).filename().string().substr(9);
    std::ifstream instanceFile(folder + "/instances_" + tag + ".csv");
    std::ifstream itemFile(folder + "/items_" + tag + ".csv");
    if (!instanceFile || !itemFile) throw std::runtime_error("cannot open " + folder);

    std::vector<Instance> instances;
    std::string header, name, family, n, replicate, capacity;

    std::getline(instanceFile, header);
    while (std::getline(instanceFile, name, ',')) {
        std::getline(instanceFile, family, ',');
        std::getline(instanceFile, n, ',');
        std::getline(instanceFile, replicate, ',');
        std::getline(instanceFile, capacity);

        Instance instance{};
        instance.name = name;
        instance.family = family;
        instance.capacity = std::stoll(capacity);
        instance.items.resize(std::stoi(n));
        instances.push_back(instance);
    }

    std::string owner, index, weight, profit;

    std::getline(itemFile, header);
    for (Instance& instance : instances) {
        for (Item& item : instance.items) {
            std::getline(itemFile, owner, ',');
            std::getline(itemFile, index, ',');
            std::getline(itemFile, weight, ',');
            std::getline(itemFile, profit);
            if (owner != instance.name) throw std::runtime_error("bad items for " + instance.name);
            item = {std::stoi(index), std::stoll(profit), std::stoll(weight)};
        }
    }
    return instances;
}

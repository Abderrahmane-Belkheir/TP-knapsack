#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "knapsack.h"

namespace fs = std::filesystem;

static void cleanLine(std::string& line) {
    if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
    if (!line.empty() && line.back() == '\r') line.pop_back();
}

static std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> fields;
    std::istringstream stream(line);
    std::string field;
    while (std::getline(stream, field, ',')) fields.push_back(field);
    return fields;
}

static long long toNumber(const std::string& text) {
    std::size_t used = 0;
    long long number = std::stoll(text, &used);
    if (used != text.size()) throw std::invalid_argument("not a whole number: " + text);
    return number;
}

template <typename Handler>
static void readCsv(const fs::path& file, std::size_t columns, Handler handle) {
    std::ifstream in(file);
    if (!in) throw std::runtime_error("cannot open " + file.string());

    std::string line;
    std::getline(in, line);

    while (std::getline(in, line)) {
        cleanLine(line);
        if (line.empty()) continue;

        std::vector<std::string> fields = split(line);
        if (fields.size() < columns) {
            throw std::runtime_error("bad line in " + file.string() + ": " + line);
        }
        handle(fields);
    }
}

std::vector<Instance> loadInstances(const std::string& folder) {
    fs::path dir(folder);
    if (dir.filename().empty()) dir = dir.parent_path();

    const std::string name = dir.filename().string();
    const std::string prefix = "knapsack_";
    if (name.compare(0, prefix.size(), prefix) != 0) {
        throw std::runtime_error("not a knapsack_nXXXX folder: " + folder);
    }
    const std::string tag = name.substr(prefix.size());

    std::vector<Instance> instances;
    std::vector<long long> expected;
    std::unordered_map<std::string, std::size_t> positions;

    readCsv(dir / ("instances_" + tag + ".csv"), 5, [&](const std::vector<std::string>& row) {
        Instance instance{};
        instance.name = row[0];
        instance.family = row[1];
        instance.replicate = static_cast<int>(toNumber(row[3]));
        instance.capacity = toNumber(row[4]);

        if (!positions.emplace(instance.name, instances.size()).second) {
            throw std::runtime_error("duplicate instance: " + instance.name);
        }
        expected.push_back(toNumber(row[2]));
        instances.push_back(instance);
    });

    readCsv(dir / ("items_" + tag + ".csv"), 4, [&](const std::vector<std::string>& row) {
        const auto found = positions.find(row[0]);
        if (found == positions.end()) {
            throw std::runtime_error("item of unknown instance: " + row[0]);
        }

        Item item{};
        item.id = static_cast<int>(toNumber(row[1]));
        item.weight = toNumber(row[2]);
        item.value = toNumber(row[3]);
        instances[found->second].items.push_back(item);
    });

    for (std::size_t i = 0; i < instances.size(); ++i) {
        if (static_cast<long long>(instances[i].items.size()) != expected[i]) {
            throw std::runtime_error("wrong item count: " + instances[i].name);
        }
    }
    return instances;
}

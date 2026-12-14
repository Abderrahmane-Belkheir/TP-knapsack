#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <new>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "knapsack.h"

namespace fs = std::filesystem;

struct Algorithm {
    std::string name;
    Result (*run)(const Instance&);
    bool fractional;
};

static const std::vector<Algorithm> algorithms = {
    {"dfs_recursive", dfsRecursive, false},
    {"dfs_iterative", dfsIterative, false},
    {"bfs", bfs, false},
    {"dp_top_down", dpTopDown, false},
    {"dp_bottom_up", dpBottomUp, false},
    {"greedy_value", greedyByValue, true},
    {"greedy_weight", greedyByWeight, true},
    {"greedy_ratio", greedyByRatio, true},
};

static const char* inputFile = "bench_in.tmp";
static const char* outputFile = "bench_out.tmp";

struct Outcome {
    std::string status;
    double timeMs = 0;
    double memoryMb = 0;
    Result result{0, {}};
};

static void writeInstance(const Instance& in) {
    std::ofstream out(inputFile);
    out << in.capacity << ' ' << in.items.size() << '\n';
    for (const Item& item : in.items) {
        out << item.id << ' ' << item.value << ' ' << item.weight << '\n';
    }
}

static Instance readInstance() {
    std::ifstream in(inputFile);
    Instance instance{};
    std::size_t n = 0;
    in >> instance.capacity >> n;
    instance.items.resize(n);
    for (Item& item : instance.items) in >> item.id >> item.value >> item.weight;
    if (!in) throw std::runtime_error("cannot read instance");
    return instance;
}

static int runChild(std::size_t index, int repetitions) {
    std::ofstream out(outputFile);
    try {
        const Instance instance = readInstance();
        Result result{0, {}};
        double total = 0;

        for (int i = 0; i < repetitions; ++i) {
            const auto start = std::chrono::steady_clock::now();
            result = algorithms.at(index).run(instance);
            const auto end = std::chrono::steady_clock::now();
            total += std::chrono::duration<double, std::milli>(end - start).count();
        }

        out << "ok\n" << std::setprecision(17) << total / repetitions << ' ' << result.value
            << ' ' << result.picks.size() << '\n';
        for (const Pick& pick : result.picks) out << pick.id << ' ' << pick.fraction << '\n';
    } catch (const std::bad_alloc&) {
        out << "out_of_memory\n";
    } catch (const std::length_error&) {
        out << "too_large\n";
    } catch (const std::exception&) {
        out << "error\n";
    }
    return 0;
}

static Outcome runWithLimit(std::size_t index, int repetitions, int limitSeconds) {
    Outcome outcome;
    std::remove(outputFile);

    char program[MAX_PATH];
    GetModuleFileNameA(nullptr, program, MAX_PATH);
    std::string command = "\"" + std::string(program) + "\" --run " + std::to_string(index) +
                          " " + std::to_string(repetitions);

    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(nullptr, &command[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                        &startup, &process)) {
        throw std::runtime_error("cannot start child process");
    }

    const DWORD wait = WaitForSingleObject(process.hProcess, limitSeconds * 1000);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
    }

    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(process.hProcess, &memory, sizeof(memory))) {
        outcome.memoryMb = memory.PeakWorkingSetSize / (1024.0 * 1024.0);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);

    if (wait == WAIT_TIMEOUT) {
        outcome.status = "timeout";
        return outcome;
    }

    std::ifstream in(outputFile);
    if (!(in >> outcome.status)) {
        outcome.status = "crash";
        return outcome;
    }
    if (outcome.status == "ok") {
        std::size_t count = 0;
        in >> outcome.timeMs >> outcome.result.value >> count;
        outcome.result.picks.resize(count);
        for (Pick& pick : outcome.result.picks) in >> pick.id >> pick.fraction;
        if (!in) outcome.status = "crash";
    }
    return outcome;
}

static bool isValid(const Instance& in, const Result& result, bool fractional) {
    std::map<int, Item> items;
    for (const Item& item : in.items) items[item.id] = item;

    std::set<int> used;
    double weight = 0;
    double value = 0;
    for (const Pick& pick : result.picks) {
        if (!items.count(pick.id) || !used.insert(pick.id).second) return false;
        if (pick.fraction <= 0 || pick.fraction > 1) return false;
        if (!fractional && pick.fraction != 1) return false;
        weight += pick.fraction * items[pick.id].weight;
        value += pick.fraction * items[pick.id].value;
    }
    return weight <= in.capacity + 1e-6 && std::abs(value - result.value) <= 1e-6;
}

static std::vector<std::pair<int, std::string>> findFolders(const std::string& root) {
    std::vector<std::pair<int, std::string>> folders;
    const std::string prefix = "knapsack_n";
    for (const auto& entry : fs::directory_iterator(root)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_directory() && name.compare(0, prefix.size(), prefix) == 0) {
            folders.push_back({std::stoi(name.substr(prefix.size())), entry.path().string()});
        }
    }
    std::sort(folders.begin(), folders.end());
    return folders;
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--run") {
        return runChild(std::stoul(argv[2]), std::stoi(argv[3]));
    }

    try {
        const std::string root = argc > 1 ? argv[1] : "knapsack_dataset_students";
        const int perFamily = argc > 2 ? std::stoi(argv[2]) : 1;
        const int repetitions = argc > 3 ? std::stoi(argv[3]) : 3;
        const int limitSeconds = argc > 4 ? std::stoi(argv[4]) : 60;
        const int maxN = argc > 5 ? std::stoi(argv[5]) : 10000;
        if (perFamily < 1 || repetitions < 1 || limitSeconds < 1) {
            throw std::invalid_argument("arguments must be positive");
        }

        std::ofstream results("results.csv");
        std::ofstream solutions("solutions.csv");
        results << "instance,family,n,capacity,algorithm,status,time_ms,memory_mb,value,valid\n";
        solutions << "instance,algorithm,items\n";

        std::set<std::pair<std::string, std::string>> gaveUp;

        for (const auto& [n, folder] : findFolders(root)) {
            if (n > maxN) break;
            std::map<std::string, int> taken;

            for (const Instance& instance : loadInstances(folder)) {
                if (taken[instance.family] >= perFamily) continue;
                ++taken[instance.family];
                writeInstance(instance);
                std::cout << instance.name << " n=" << n << ' ' << instance.family << std::endl;

                double optimum = -1;
                for (std::size_t i = 0; i < algorithms.size(); ++i) {
                    const Algorithm& algorithm = algorithms[i];
                    const auto key = std::make_pair(algorithm.name, instance.family);

                    Outcome outcome;
                    if (gaveUp.count(key)) {
                        outcome.status = "skipped";
                    } else {
                        outcome = runWithLimit(i, repetitions, limitSeconds);
                    }
                    if (outcome.status == "timeout" || outcome.status == "out_of_memory" ||
                        outcome.status == "too_large") {
                        gaveUp.insert(key);
                    }

                    results << instance.name << ',' << instance.family << ',' << n << ','
                            << instance.capacity << ',' << algorithm.name << ','
                            << outcome.status << ',';

                    if (outcome.status != "ok") {
                        results << ',' << outcome.memoryMb << ",,\n";
                        continue;
                    }

                    const bool valid = isValid(instance, outcome.result, algorithm.fractional);
                    results << std::setprecision(10) << outcome.timeMs << ',' << outcome.memoryMb
                            << ',' << outcome.result.value << ',' << valid << '\n';

                    solutions << instance.name << ',' << algorithm.name << ',';
                    for (const Pick& pick : outcome.result.picks) {
                        solutions << pick.id << ':' << pick.fraction << ';';
                    }
                    solutions << '\n';

                    if (!algorithm.fractional) {
                        if (optimum < 0) optimum = outcome.result.value;
                        if (outcome.result.value != optimum) {
                            std::cout << "  MISMATCH: " << algorithm.name << std::endl;
                        }
                    }
                }
                results.flush();
                solutions.flush();
            }
        }
        std::remove(inputFile);
        std::remove(outputFile);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}

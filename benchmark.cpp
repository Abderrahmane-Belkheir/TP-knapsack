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

static const char* datasetFolder = "knapsack_dataset_students";
static const char* resultsFile = "results.csv";
static const char* solutionsFile = "solutions.csv";
static const char* inputFile = "bench_in.tmp";
static const char* outputFile = "bench_out.tmp";

static const int maxRepetitions = 3;
static const double repetitionBudgetMs = 2000;
static const int limitSeconds = 30;
static const int attemptsBeforeGivingUp = 5;
static const int savedSolutionsPerFamily = 1;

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

static int runChild(std::size_t index) {
    std::ofstream out(outputFile);
    try {
        const Instance instance = readInstance();
        Result result{0, {}};
        double total = 0;
        int runs = 0;

        while (runs < maxRepetitions && (runs == 0 || total < repetitionBudgetMs)) {
            const auto start = std::chrono::steady_clock::now();
            result = algorithms.at(index).run(instance);
            const auto end = std::chrono::steady_clock::now();
            total += std::chrono::duration<double, std::milli>(end - start).count();
            ++runs;
        }

        out << "ok\n" << std::setprecision(17) << total / runs << ' ' << result.value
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

static SIZE_T memoryBudget() {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);
    const double budget = static_cast<double>(status.ullAvailPhys) * 0.8;
    return static_cast<SIZE_T>(std::max(budget, 256.0 * 1024 * 1024));
}

static Outcome runWithLimit(std::size_t index) {
    Outcome outcome;
    std::remove(outputFile);

    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limits.ProcessMemoryLimit = memoryBudget();
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits,
                                         sizeof(limits))) {
        throw std::runtime_error("cannot set the memory limit");
    }

    char program[MAX_PATH];
    GetModuleFileNameA(nullptr, program, MAX_PATH);
    std::string command = "\"" + std::string(program) + "\" --run " + std::to_string(index);

    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(nullptr, &command[0], nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        nullptr, &startup, &process)) {
        throw std::runtime_error("cannot start child process");
    }
    if (!AssignProcessToJobObject(job, process.hProcess)) {
        TerminateProcess(process.hProcess, 1);
        throw std::runtime_error("cannot apply the memory limit");
    }
    ResumeThread(process.hThread);

    const DWORD wait = WaitForSingleObject(process.hProcess, limitSeconds * 1000);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
    }

    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(process.hProcess, &memory, sizeof(memory))) {
        outcome.memoryMb = memory.PeakWorkingSetSize / (1024.0 * 1024.0);
    }
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CloseHandle(job);

    if (wait == WAIT_TIMEOUT) {
        outcome.status = "timeout";
        return outcome;
    }

    std::ifstream in(outputFile);
    if (!(in >> outcome.status)) {
        const bool memoryExit = exitCode == 0xC00000FD || exitCode == 0xC0000017 ||
                                exitCode == 0xC000012D;
        const bool atLimit = outcome.memoryMb * 1024.0 * 1024.0 >=
                             0.9 * static_cast<double>(limits.ProcessMemoryLimit);
        outcome.status = memoryExit && atLimit ? "out_of_memory" : "crash";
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

static bool failed(const std::string& status) {
    return status == "timeout" || status == "out_of_memory" || status == "too_large" ||
           status == "crash" || status == "error";
}

struct Group {
    int n = 0;
    int attempts = 0;
    int failures = 0;
    bool gaveUp = false;
};

static std::string groupKey(const std::string& algorithm, const std::string& family) {
    return algorithm + "|" + family;
}

static void record(Group& group, int n, const std::string& status) {
    if (status == "not_attempted") {
        group.gaveUp = true;
        return;
    }
    if (group.n != n) {
        group.n = n;
        group.attempts = 0;
        group.failures = 0;
    }
    ++group.attempts;
    if (failed(status)) ++group.failures;
    if (group.attempts >= attemptsBeforeGivingUp && group.failures == group.attempts) {
        group.gaveUp = true;
    }
}

static void readPrevious(const std::string& path, std::set<std::string>& done,
                         std::map<std::string, Group>& groups) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        std::vector<std::string> fields;
        std::istringstream stream(line);
        std::string field;
        while (std::getline(stream, field, ',')) fields.push_back(field);
        if (fields.size() < 6) continue;

        done.insert(fields[0] + "," + fields[4]);
        record(groups[groupKey(fields[4], fields[1])], std::stoi(fields[2]), fields[5]);
    }
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--run") {
        return runChild(std::stoul(argv[2]));
    }

    try {
        if (argc != 1) throw std::invalid_argument("this program takes no arguments");
        if (!fs::is_directory(datasetFolder)) {
            throw std::runtime_error(std::string("dataset folder not found: ") + datasetFolder +
                                     " (run the program from the folder that contains it)");
        }

        std::set<std::string> done;
        std::map<std::string, Group> groups;
        readPrevious(resultsFile, done, groups);
        const bool newResults = !fs::exists(resultsFile);
        const bool newSolutions = !fs::exists(solutionsFile);

        std::ofstream results(resultsFile, std::ios::app);
        std::ofstream solutions(solutionsFile, std::ios::app);
        if (!results || !solutions) throw std::runtime_error("cannot open output files");
        if (newResults) {
            results << "instance,family,n,capacity,algorithm,status,time_ms,memory_mb,value,valid\n";
        }
        if (newSolutions) solutions << "instance,algorithm,items\n";

        for (const auto& [n, folder] : findFolders(datasetFolder)) {
            std::map<std::string, int> seen;

            for (const Instance& instance : loadInstances(folder)) {
                const int index = seen[instance.family]++;
                bool announced = false;
                double optimum = -1;

                for (std::size_t i = 0; i < algorithms.size(); ++i) {
                    const Algorithm& algorithm = algorithms[i];
                    if (done.count(instance.name + "," + algorithm.name)) continue;

                    Group& group = groups[groupKey(algorithm.name, instance.family)];
                    results << instance.name << ',' << instance.family << ',' << n << ','
                            << instance.capacity << ',' << algorithm.name << ',';

                    if (group.gaveUp) {
                        results << "not_attempted,,,,\n";
                        results.flush();
                        continue;
                    }

                    if (!announced) {
                        writeInstance(instance);
                        std::cout << instance.name << " n=" << n << ' ' << instance.family
                                  << std::endl;
                        announced = true;
                    }

                    std::cout << "  " << algorithm.name << " ... " << std::flush;
                    const Outcome outcome = runWithLimit(i);
                    std::cout << outcome.status;
                    if (outcome.status == "ok") std::cout << ' ' << outcome.timeMs << " ms";
                    std::cout << std::endl;
                    record(group, n, outcome.status);
                    results << outcome.status << ',';

                    if (outcome.status != "ok") {
                        results << ',' << outcome.memoryMb << ",,\n";
                        results.flush();
                        continue;
                    }

                    const bool valid = isValid(instance, outcome.result, algorithm.fractional);
                    results << std::setprecision(10) << outcome.timeMs << ',' << outcome.memoryMb
                            << ',' << outcome.result.value << ',' << valid << '\n';
                    results.flush();

                    if (index < savedSolutionsPerFamily) {
                        solutions << instance.name << ',' << algorithm.name << ',';
                        for (const Pick& pick : outcome.result.picks) {
                            solutions << pick.id << ':' << pick.fraction << ';';
                        }
                        solutions << '\n';
                        solutions.flush();
                    }

                    if (!algorithm.fractional) {
                        if (optimum < 0) optimum = outcome.result.value;
                        if (outcome.result.value != optimum) {
                            std::cout << "  MISMATCH: " << algorithm.name << std::endl;
                        }
                    }
                }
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

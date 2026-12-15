#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "Psapi.lib")
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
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
#include <vector>

#include "knapsack.h"

namespace fs = std::filesystem;

struct Algorithm {
    const char* name;
    Result (*run)(const Instance&);
    bool fractional;
    DWORD timeLimitMs;
};

static const std::vector<Algorithm> algorithms = {
    {"dfs_recursive", dfsRecursive, false, 60'000},
    {"dfs_iterative", dfsIterative, false, 60'000},
    {"bfs", bfs, false, 60'000},
    {"dp_top_down", dpTopDown, false, 120'000},
    {"dp_bottom_up", dpBottomUp, false, 120'000},
    {"greedy_value", greedyByValue, true, 10'000},
    {"greedy_weight", greedyByWeight, true, 10'000},
    {"greedy_ratio", greedyByRatio, true, 10'000},
};

static constexpr const char* DATASET_FOLDER = "knapsack_dataset_students";
static constexpr const char* RESULTS_FILE = "results.csv";
static constexpr const char* SOLUTIONS_FILE = "solutions.csv";
static constexpr const char* INPUT_FILE = "bench_in.tmp";
static constexpr const char* OUTPUT_FILE = "bench_out.tmp";
static constexpr int MAX_REPETITIONS = 3;
static constexpr double REPETITION_BUDGET_MS = 2'000.0;
static constexpr int SAVED_SOLUTIONS_PER_FAMILY = 1;

struct Outcome {
    std::string status;
    double timeMs = 0.0;
    double memoryMb = 0.0;
    Result result{0.0, {}};
};

struct GroupState {
    bool stopped = false;
};

static std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

static const Algorithm* findAlgorithm(const std::string& name) {
    const std::string wanted = lower(name);
    for (const Algorithm& algorithm : algorithms) {
        if (wanted == algorithm.name) return &algorithm;
    }
    return nullptr;
}

static void writeInstance(const Instance& instance) {
    std::ofstream out(INPUT_FILE, std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create temporary instance file");
    out << instance.capacity << ' ' << instance.items.size() << '\n';
    for (const Item& item : instance.items) {
        out << item.id << ' ' << item.value << ' ' << item.weight << '\n';
    }
    if (!out) throw std::runtime_error("failed writing temporary instance file");
}

static Instance readInstance() {
    std::ifstream in(INPUT_FILE);
    if (!in) throw std::runtime_error("cannot open temporary instance file");

    Instance instance{};
    std::size_t count = 0;
    in >> instance.capacity >> count;
    instance.items.resize(count);
    for (Item& item : instance.items) {
        in >> item.id >> item.value >> item.weight;
    }
    if (!in) throw std::runtime_error("invalid temporary instance file");
    return instance;
}

static int runChild(const Algorithm& algorithm) {
    try {
        const Instance instance = readInstance();
        Result result{0.0, {}};
        double totalMs = 0.0;
        int runs = 0;

        do {
            const auto start = std::chrono::steady_clock::now();
            result = algorithm.run(instance);
            const auto finish = std::chrono::steady_clock::now();
            totalMs += std::chrono::duration<double, std::milli>(finish - start).count();
            ++runs;
        } while (runs < MAX_REPETITIONS && totalMs < REPETITION_BUDGET_MS);

        std::ofstream out(OUTPUT_FILE, std::ios::trunc);
        if (!out) return 10;
        out << "ok\n" << std::setprecision(17)
            << totalMs / runs << ' ' << result.value << ' ' << result.picks.size() << '\n';
        for (const Pick& pick : result.picks) {
            out << pick.id << ' ' << std::setprecision(17) << pick.fraction << '\n';
        }
        return out ? 0 : 11;
    } catch (const std::bad_alloc&) {
        std::ofstream out(OUTPUT_FILE, std::ios::trunc);
        out << "out_of_memory\n";
        return 20;
    } catch (const std::length_error&) {
        std::ofstream out(OUTPUT_FILE, std::ios::trunc);
        out << "too_large\n";
        return 21;
    } catch (const std::exception&) {
        std::ofstream out(OUTPUT_FILE, std::ios::trunc);
        out << "error\n";
        return 22;
    }
}

static SIZE_T getMemoryLimit() {
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (!GlobalMemoryStatusEx(&memory)) {
        throw std::runtime_error("GlobalMemoryStatusEx failed");
    }

    const unsigned long long available = memory.ullAvailPhys;
    const unsigned long long limit = available * 80ULL / 100ULL;
    if (limit < 64ULL * 1024ULL * 1024ULL) {
        throw std::runtime_error("less than 64 MB of physical memory is available");
    }
    return static_cast<SIZE_T>(limit);
}

static Outcome runWithLimit(const Algorithm& algorithm, const Instance& instance) {
    Outcome outcome;
    std::remove(OUTPUT_FILE);
    writeInstance(instance);

    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    if (!job) throw std::runtime_error("CreateJobObject failed");

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    limits.ProcessMemoryLimit = getMemoryLimit();
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                 &limits, sizeof(limits))) {
        CloseHandle(job);
        throw std::runtime_error("SetInformationJobObject failed");
    }

    char executable[MAX_PATH]{};
    const DWORD executableLength = GetModuleFileNameA(nullptr, executable, MAX_PATH);
    if (executableLength == 0 || executableLength >= MAX_PATH) {
        CloseHandle(job);
        throw std::runtime_error("cannot determine executable path");
    }

    std::string command = "\"" + std::string(executable) + "\" --run " + algorithm.name;
    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (!CreateProcessA(nullptr, command.data(), nullptr, nullptr, FALSE,
                        CREATE_SUSPENDED, nullptr, nullptr, &startup, &process)) {
        CloseHandle(job);
        throw std::runtime_error("CreateProcess failed");
    }

    if (!AssignProcessToJobObject(job, process.hProcess)) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        CloseHandle(job);
        throw std::runtime_error("AssignProcessToJobObject failed");
    }

    if (ResumeThread(process.hThread) == static_cast<DWORD>(-1)) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        CloseHandle(job);
        throw std::runtime_error("ResumeThread failed");
    }

    const DWORD waitResult = WaitForSingleObject(process.hProcess, algorithm.timeLimitMs);
    const bool timedOut = (waitResult == WAIT_TIMEOUT);
    if (timedOut) {
        TerminateProcess(process.hProcess, 2);
        WaitForSingleObject(process.hProcess, INFINITE);
    } else if (waitResult == WAIT_FAILED) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
    }

    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(process.hProcess,
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {

        outcome.memoryMb = counters.PeakPagefileUsage / (1024.0 * 1024.0);
    }

    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jobInfo{};
    const bool gotJobInfo = QueryInformationJobObject(job,
        JobObjectExtendedLimitInformation, &jobInfo, sizeof(jobInfo), nullptr) != FALSE;

    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    CloseHandle(job);

    if (timedOut) {
        outcome.status = "timeout";
        return outcome;
    }
    if (waitResult == WAIT_FAILED) {
        outcome.status = "error";
        return outcome;
    }

    std::ifstream in(OUTPUT_FILE);
    if (!(in >> outcome.status)) {
        const bool memoryException =
            exitCode == 0xC0000017UL || 
            exitCode == 0xC000012DUL;   
        const bool nearLimit = gotJobInfo && limits.ProcessMemoryLimit > 0 &&
            jobInfo.PeakProcessMemoryUsed >= limits.ProcessMemoryLimit * 95 / 100;
        outcome.status = (memoryException || nearLimit) ? "out_of_memory" : "crash";
        return outcome;
    }

    if (outcome.status == "ok") {
        
        if (exitCode != 0) {
            outcome.status = "crash";
            return outcome;
        }
        std::size_t pickCount = 0;
        in >> outcome.timeMs >> outcome.result.value >> pickCount;
        if (!in || pickCount > 10'000'000) {
            outcome.status = "crash";
            return outcome;
        }
        outcome.result.picks.resize(pickCount);
        for (Pick& pick : outcome.result.picks) in >> pick.id >> pick.fraction;
        if (!in || !std::isfinite(outcome.timeMs) || !std::isfinite(outcome.result.value))
            outcome.status = "crash";
    }
    return outcome;
}

static bool isValid(const Instance& instance, const Result& result, bool fractional) {
    std::map<int, Item> byId;
    for (const Item& item : instance.items) byId[item.id] = item;

    std::set<int> selected;
    double totalWeight = 0.0;
    double totalValue = 0.0;
    for (const Pick& pick : result.picks) {
        const auto found = byId.find(pick.id);
        if (found == byId.end() || !selected.insert(pick.id).second) return false;
        if (!std::isfinite(pick.fraction) || pick.fraction <= 0.0 || pick.fraction > 1.0)
            return false;
        if (!fractional && std::abs(pick.fraction - 1.0) > 1e-9) return false;
        totalWeight += pick.fraction * static_cast<double>(found->second.weight);
        totalValue += pick.fraction * static_cast<double>(found->second.value);
    }

    return totalWeight <= static_cast<double>(instance.capacity) + 1e-6 &&
           std::abs(totalValue - result.value) <= 1e-6;
}

static std::vector<std::pair<int, std::string>> findFolders(const std::string& root) {
    std::vector<std::pair<int, std::string>> folders;
    const std::string prefix = "knapsack_n";
    for (const auto& entry : fs::directory_iterator(root)) {
        if (!entry.is_directory()) continue;
        const std::string name = entry.path().filename().string();
        if (name.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string suffix = name.substr(prefix.size());
        try {
            std::size_t used = 0;
            const int n = std::stoi(suffix, &used);
            if (used == suffix.size()) folders.emplace_back(n, entry.path().string());
        } catch (const std::exception&) {
            
        }
    }
    std::sort(folders.begin(), folders.end());
    return folders;
}

static void readPrevious(const std::string& path,
                         std::set<std::string>& completed,
                         std::map<std::string, GroupState>& stoppedGroups) {
    std::ifstream in(path);
    if (!in) return;
    std::string line;
    std::getline(in, line); 
    while (std::getline(in, line)) {
        std::vector<std::string> fields;
        std::istringstream row(line);
        std::string field;
        while (std::getline(row, field, ',')) fields.push_back(field);
        if (fields.size() < 6) continue;
        const std::string instanceName = fields[0];
        const std::string family = fields[1];
        const std::string algorithmName = fields[4];
        const std::string status = fields[5];
        completed.insert(instanceName + "|" + algorithmName);
        if (status == "timeout" || status == "out_of_memory") {
            stoppedGroups[algorithmName + "|" + family].stopped = true;
        }
    }
}

static void writeNotAttempted(std::ofstream& results, const Instance& instance,
                              int n, const Algorithm& algorithm) {
    results << instance.name << ',' << instance.family << ',' << n << ','
            << instance.capacity << ',' << algorithm.name << ",not_attempted,,,,\n";
    results.flush(); 
}

static void appendSolution(std::ofstream& solutions, const Instance& instance,
                           const Algorithm& algorithm, const Result& result) {
    solutions << instance.name << ',' << algorithm.name << ',';
    for (const Pick& pick : result.picks) {
        solutions << pick.id << ':' << std::setprecision(17) << pick.fraction << ';';
    }
    solutions << '\n';
    solutions.flush();
}

int main(int argc, char** argv) {
    
    if (argc == 3 && lower(argv[1]) == "--run") {
        const Algorithm* algorithm = findAlgorithm(argv[2]);
        if (!algorithm) return 1;
        return runChild(*algorithm);
    }

    try {
        if (argc != 2) {
            std::cerr << "Usage: knapsack.exe <ALGORITHM_NAME>\n"
                      << "Algorithms: DFS_RECURSIVE, DFS_ITERATIVE, BFS, DP_TOP_DOWN, "
                         "DP_BOTTOM_UP, GREEDY_VALUE, GREEDY_WEIGHT, GREEDY_RATIO\n";
            return 1;
        }

        const Algorithm* selected = findAlgorithm(argv[1]);
        if (!selected) {
            std::cerr << "Unknown algorithm: " << argv[1] << '\n';
            std::cerr << "Available algorithms: DFS_RECURSIVE, DFS_ITERATIVE, BFS, "
                         "DP_TOP_DOWN, DP_BOTTOM_UP, GREEDY_VALUE, GREEDY_WEIGHT, "
                         "GREEDY_RATIO\n";
            return 1;
        }

        if (!fs::is_directory(DATASET_FOLDER)) {
            throw std::runtime_error(std::string("dataset folder not found: ") + DATASET_FOLDER);
        }

        std::set<std::string> completed;
        std::map<std::string, GroupState> stoppedGroups;
        readPrevious(RESULTS_FILE, completed, stoppedGroups);

        const bool newResults = !fs::exists(RESULTS_FILE) || fs::file_size(RESULTS_FILE) == 0;
        const bool newSolutions = !fs::exists(SOLUTIONS_FILE) || fs::file_size(SOLUTIONS_FILE) == 0;
        std::ofstream results(RESULTS_FILE, std::ios::app);
        std::ofstream solutions(SOLUTIONS_FILE, std::ios::app);
        if (!results || !solutions) throw std::runtime_error("cannot open CSV output files");
        if (newResults) {
            results << "instance,family,n,capacity,algorithm,status,time_ms,memory_mb,value,valid\n";
            results.flush();
        }
        if (newSolutions) {
            solutions << "instance,algorithm,items\n";
            solutions.flush();
        }

        bool sawTimeout = false;
        bool sawMemoryLimit = false;
        std::size_t totalInstances = 0;
        std::size_t processedInstances = 0;

        for (const auto& [n, folder] : findFolders(DATASET_FOLDER)) {

            {
                std::vector<Instance> batch = loadInstances(folder);
                totalInstances += batch.size();
                std::map<std::string, int> familyIndex;

                std::cout << "\nLoading " << batch.size() << " instances from "
                          << folder << " for " << selected->name << "\n";

                for (const Instance& instance : batch) {
                    ++processedInstances;
                    const std::string doneKey = instance.name + "|" + selected->name;
                    const std::string groupKey = std::string(selected->name) + "|" + instance.family;
                    const int familyPosition = familyIndex[instance.family]++;

                    if (completed.count(doneKey)) continue;
                    if (stoppedGroups[groupKey].stopped) {
                        writeNotAttempted(results, instance, n, *selected);
                        completed.insert(doneKey);
                        continue;
                    }

                    std::cout << '[' << processedInstances << "] " << instance.name
                              << " n=" << n << " family=" << instance.family
                              << " : " << selected->name << " ... " << std::flush;

                    const Outcome outcome = runWithLimit(*selected, instance);
                    std::cout << outcome.status;
                    if (outcome.status == "ok") {
                        std::cout << " | " << outcome.timeMs << " ms | "
                                  << outcome.memoryMb << " MB";
                    }
                    std::cout << '\n';

                    results << instance.name << ',' << instance.family << ',' << n << ','
                            << instance.capacity << ',' << selected->name << ','
                            << outcome.status << ',';

                    if (outcome.status == "ok") {
                        const bool valid = isValid(instance, outcome.result, selected->fractional);
                        results << std::setprecision(12) << outcome.timeMs << ','
                                << outcome.memoryMb << ',' << outcome.result.value << ','
                                << (valid ? "true" : "false") << '\n';

                        if (familyPosition < SAVED_SOLUTIONS_PER_FAMILY) {
                            appendSolution(solutions, instance, *selected, outcome.result);
                        }
                    } else {
                        results << ',' << outcome.memoryMb << ",,\n";
                    }
                    results.flush();
                    completed.insert(doneKey);

                    if (outcome.status == "timeout") {
                        sawTimeout = true;
                        stoppedGroups[groupKey].stopped = true;
                        std::cout << "Stopping " << selected->name << " for family "
                                  << instance.family << " at n=" << n
                                  << " because of timeout.\n";
                    } else if (outcome.status == "out_of_memory") {
                        sawMemoryLimit = true;
                        stoppedGroups[groupKey].stopped = true;
                        std::cout << "Stopping " << selected->name << " for family "
                                  << instance.family << " at n=" << n
                                  << " because of memory limit.\n";
                    }
                }
            } 
        }

        std::remove(INPUT_FILE);
        std::remove(OUTPUT_FILE);
        std::cout << "\nFinished " << selected->name << ".\n";
        if (sawMemoryLimit) return 3;
        if (sawTimeout) return 2;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Benchmark error: " << error.what() << '\n';
        return 1;
    }
}

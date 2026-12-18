
#define NOMINMAX

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include <climits>

#include "knapsack.h"

namespace fs = std::filesystem;

static constexpr const char* DATASET_FOLDER = "knapsack_dataset_students";
static constexpr const char* RESULTS_FILE = "results.csv";
static constexpr const char* SOLUTIONS_FILE = "solutions.csv";

struct Algorithm {
    const char* name;
    bool fractional;
};

static const std::vector<Algorithm> algorithms = {
    {"dfs_recursive", false},
    {"dfs_iterative", false},
    {"bfs", false},
    {"dp_top_down", false},
    {"dp_bottom_up", false},
    {"greedy_value", true},
    {"greedy_weight", true},
    {"greedy_ratio", true}
};

struct ResultRow {
    std::string instance;
    std::string family;
    std::string algorithm;
    std::string status;
    double timeMs = 0.0;
    double memoryMb = 0.0;
    double value = 0.0;
    std::string benchmarkValid;
    long long capacity = -1;
    int n = -1;
};

struct Validation {
    std::string instance;
    std::string family;
    std::string algorithm;
    std::string benchmarkStatus;
    std::string validationStatus;
    std::string message;

    double reportedValue = 0.0;
    double calculatedValue = 0.0;
    double totalWeight = 0.0;
    long long capacity = 0;
};

struct Pick {
    int id;
    double fraction;
};

using Key = std::pair<std::string, std::string>;

static std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
    return value;
}

static std::string trim(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";

    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

static std::string csvEscape(const std::string& value) {
    std::string result = "\"";

    for (char c : value) {
        if (c == '"') result += "\"\"";
        else result += c;
    }

    result += '"';
    return result;
}

// CSV parser supporting quoted fields and escaped quotes.
static std::vector<std::string> parseCSVLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;

    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];

        if (c == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                field += '"';
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (c == ',' && !quoted) {
            fields.push_back(trim(field));
            field.clear();
        } else {
            field += c;
        }
    }

    fields.push_back(trim(field));
    return fields;
}

static std::map<std::string, size_t> makeHeader(
    const std::vector<std::string>& fields
) {
    std::map<std::string, size_t> header;

    for (size_t i = 0; i < fields.size(); ++i) {
        header[lower(trim(fields[i]))] = i;
    }

    return header;
}

static bool getField(
    const std::vector<std::string>& row,
    const std::map<std::string, size_t>& header,
    const std::string& name,
    std::string& value
) {
    auto it = header.find(lower(name));

    if (it == header.end() || it->second >= row.size())
        return false;

    value = row[it->second];
    return true;
}

static bool parseDouble(const std::string& text, double& value) {
    try {
        size_t used = 0;
        const std::string s = trim(text);

        if (s.empty()) return false;

        value = std::stod(s, &used);

        return used == s.size() && std::isfinite(value);
    } catch (...) {
        return false;
    }
}

static bool parseInteger(const std::string& text, long long& value) {
    try {
        size_t used = 0;
        const std::string s = trim(text);

        if (s.empty()) return false;

        value = std::stoll(s, &used);

        return used == s.size();
    } catch (...) {
        return false;
    }
}

static const Algorithm* findAlgorithm(const std::string& name) {
    const std::string wanted = lower(trim(name));

    for (const Algorithm& algorithm : algorithms) {
        if (wanted == algorithm.name)
            return &algorithm;
    }

    return nullptr;
}

// Same folder-discovery and sorting logic as the benchmark.
static std::vector<std::pair<int, std::string>> findFolders(
    const std::string& root
) {
    std::vector<std::pair<int, std::string>> folders;

    const std::string prefix = "knapsack_n";

    for (const auto& entry : fs::directory_iterator(root)) {
        if (!entry.is_directory()) continue;

        const std::string name = entry.path().filename().string();

        if (name.compare(0, prefix.size(), prefix) != 0)
            continue;

        const std::string suffix = name.substr(prefix.size());

        try {
            size_t used = 0;
            const int n = std::stoi(suffix, &used);

            if (used == suffix.size()) {
                folders.emplace_back(n, entry.path().string());
            }
        } catch (...) {
            // Ignore directory names that do not contain a valid n.
        }
    }

    std::sort(folders.begin(), folders.end());
    return folders;
}

static bool loadResults(
    const std::string& filename,
    std::map<Key, ResultRow>& results
) {
    std::ifstream in(filename);

    if (!in) {
        std::cerr << "Cannot open " << filename << '\n';
        return false;
    }

    std::string line;

    if (!std::getline(in, line)) {
        std::cerr << "Empty results file.\n";
        return false;
    }

    const auto header = makeHeader(parseCSVLine(line));

    const std::vector<std::string> required = {
        "instance", "family", "algorithm", "status",
        "time_ms", "memory_mb", "value"
    };

    for (const auto& field : required) {
        if (!header.count(field)) {
            std::cerr << "Missing results.csv column: " << field << '\n';
            return false;
        }
    }

    int lineNumber = 1;

    while (std::getline(in, line)) {
        ++lineNumber;

        if (trim(line).empty()) continue;

        const auto row = parseCSVLine(line);

        ResultRow result;
        std::string timeText, memoryText, valueText;
        std::string capacityText, nText;

        if (!getField(row, header, "instance", result.instance) ||
            !getField(row, header, "family", result.family) ||
            !getField(row, header, "algorithm", result.algorithm) ||
            !getField(row, header, "status", result.status) ||
            !getField(row, header, "time_ms", timeText) ||
            !getField(row, header, "memory_mb", memoryText) ||
            !getField(row, header, "value", valueText)) {
            std::cerr << "Invalid results row at line "
                      << lineNumber << '\n';
            return false;
        }

        result.instance = trim(result.instance);
        result.family = trim(result.family);
        result.algorithm = lower(trim(result.algorithm));
        result.status = lower(trim(result.status));

        // Numeric values may be empty for unsuccessful executions.
        if (!timeText.empty() && !parseDouble(timeText, result.timeMs)) {
            std::cerr << "Invalid time at results line "
                      << lineNumber << '\n';
            return false;
        }

        if (!memoryText.empty() && !parseDouble(memoryText, result.memoryMb)) {
            std::cerr << "Invalid memory at results line "
                      << lineNumber << '\n';
            return false;
        }

        if (!valueText.empty() && !parseDouble(valueText, result.value)) {
            std::cerr << "Invalid value at results line "
                      << lineNumber << '\n';
            return false;
        }

        if (getField(row, header, "valid", result.benchmarkValid)) {
            result.benchmarkValid = lower(trim(result.benchmarkValid));
        }

        if (getField(row, header, "capacity", capacityText) &&
            !capacityText.empty()) {
            if (!parseInteger(capacityText, result.capacity)) {
                std::cerr << "Invalid capacity at results line "
                          << lineNumber << '\n';
                return false;
            }
        }

        if (getField(row, header, "n", nText) && !nText.empty()) {
            long long parsedN;

            if (!parseInteger(nText, parsedN) ||
                parsedN < 0 || parsedN > INT_MAX) {
                std::cerr << "Invalid n at results line "
                          << lineNumber << '\n';
                return false;
            }

            result.n = static_cast<int>(parsedN);
        }

        Key key = {result.instance, result.algorithm};

        if (!results.emplace(key, result).second) {
            std::cerr << "Duplicate result row: "
                      << result.instance << " / "
                      << result.algorithm << '\n';
            return false;
        }
    }

    return true;
}

static bool loadSolutions(
    const std::string& filename,
    std::map<Key, std::string>& solutions
) {
    std::ifstream in(filename);

    if (!in) {
        std::cerr << "Cannot open " << filename << '\n';
        return false;
    }

    std::string line;

    if (!std::getline(in, line)) {
        std::cerr << "Empty solutions file.\n";
        return false;
    }

    const auto header = makeHeader(parseCSVLine(line));

    if (!header.count("instance") ||
        !header.count("algorithm") ||
        !header.count("items")) {
        std::cerr << "solutions.csv must contain: "
                     "instance,algorithm,items\n";
        return false;
    }

    int lineNumber = 1;

    while (std::getline(in, line)) {
        ++lineNumber;

        if (trim(line).empty()) continue;

        const auto row = parseCSVLine(line);

        std::string instance, algorithm, items;

        if (!getField(row, header, "instance", instance) ||
            !getField(row, header, "algorithm", algorithm) ||
            !getField(row, header, "items", items)) {
            std::cerr << "Invalid solutions row at line "
                      << lineNumber << '\n';
            return false;
        }

        Key key = {
            trim(instance),
            lower(trim(algorithm))
        };

        if (!solutions.emplace(key, items).second) {
            std::cerr << "Duplicate solution row: "
                      << key.first << " / " << key.second << '\n';
            return false;
        }
    }

    return true;
}

// Matches the benchmark's id:fraction; representation.
static bool parsePicks(
    const std::string& text,
    std::vector<Pick>& picks
) {
    picks.clear();

    std::stringstream stream(text);
    std::string token;

    while (std::getline(stream, token, ';')) {
        token = trim(token);

        if (token.empty()) continue;

        const size_t colon = token.find(':');

        if (colon == std::string::npos)
            return false;

        long long id;
        double fraction;

        if (!parseInteger(token.substr(0, colon), id) ||
            !parseDouble(token.substr(colon + 1), fraction) ||
            id < 0 || id > INT_MAX) {
            return false;
        }

        picks.push_back({
            static_cast<int>(id),
            fraction
        });
    }

    return true;
}

static Validation validateSolution(
    const Instance& instance,
    const ResultRow& result,
    const std::string& solutionText
) {
    Validation validation;

    validation.instance = instance.name;
    validation.family = instance.family;
    validation.algorithm = result.algorithm;
    validation.benchmarkStatus = result.status;
    validation.capacity = instance.capacity;
    validation.reportedValue = result.value;

    std::vector<std::string> errors;

    const Algorithm* algorithm = findAlgorithm(result.algorithm);

    if (!algorithm) {
        validation.validationStatus = "ERROR";
        validation.message = "Unknown algorithm name";
        return validation;
    }

    if (result.capacity != -1 &&
        result.capacity != instance.capacity) {
        errors.push_back("Capacity differs from original instance");
    }

    std::vector<Pick> picks;

    if (!parsePicks(solutionText, picks)) {
        validation.validationStatus = "ERROR";
        validation.message = "Invalid items field format";
        return validation;
    }

    std::map<int, Item> itemsByID;

    for (const Item& item : instance.items) {
        if (!itemsByID.emplace(item.id, item).second) {
            errors.push_back("Duplicate item ID in original instance");
        }
    }

    std::set<int> selectedIDs;

    long double totalWeight = 0.0L;
    long double totalValue = 0.0L;

    for (const Pick& pick : picks) {
        if (!selectedIDs.insert(pick.id).second) {
            errors.push_back(
                "Duplicate selected item ID: " + std::to_string(pick.id)
            );
            continue;
        }

        auto itemIt = itemsByID.find(pick.id);

        if (itemIt == itemsByID.end()) {
            errors.push_back(
                "Unknown selected item ID: " + std::to_string(pick.id)
            );
            continue;
        }

        if (!std::isfinite(pick.fraction) ||
            pick.fraction <= 0.0 ||
            pick.fraction > 1.0) {
            errors.push_back(
                "Invalid fraction for item " + std::to_string(pick.id)
            );
            continue;
        }

        if (!algorithm->fractional &&
            std::abs(pick.fraction - 1.0) > 1e-9) {
            errors.push_back(
                "Fractional selection in 0/1 algorithm: " +
                std::to_string(pick.id)
            );
            continue;
        }

        const Item& item = itemIt->second;

        totalWeight +=
            static_cast<long double>(item.weight) * pick.fraction;

        totalValue +=
            static_cast<long double>(item.value) * pick.fraction;
    }

    validation.totalWeight = static_cast<double>(totalWeight);
    validation.calculatedValue = static_cast<double>(totalValue);

    if (totalWeight > static_cast<long double>(instance.capacity) + 1e-9L) {
        errors.push_back("Capacity exceeded");
    }

    const double tolerance =
        1e-6 + 1e-9 * std::max(1.0, std::abs(result.value));

    if (std::abs(validation.calculatedValue - result.value) > tolerance) {
        errors.push_back("Reported value differs from recalculated value");
    }

    if (errors.empty()) {
        validation.validationStatus = "VALID";
        validation.message = "All checks passed";
    } else {
        validation.validationStatus = "INVALID";

        for (size_t i = 0; i < errors.size(); ++i) {
            if (i) validation.message += " | ";
            validation.message += errors[i];
        }
    }

    return validation;
}

static void writeValidation(
    std::ofstream& out,
    const Validation& v
) {
    out << csvEscape(v.instance) << ','
        << csvEscape(v.family) << ','
        << csvEscape(v.algorithm) << ','
        << csvEscape(v.benchmarkStatus) << ','
        << csvEscape(v.validationStatus) << ','
        << std::setprecision(15) << v.reportedValue << ','
        << v.calculatedValue << ','
        << v.totalWeight << ','
        << v.capacity << ','
        << csvEscape(v.message) << '\n';
}

int main() {
    try {
        if (!fs::is_directory(DATASET_FOLDER)) {
            std::cerr << "Dataset folder not found: "
                      << DATASET_FOLDER << '\n';
            return 1;
        }

        std::map<Key, ResultRow> results;
        std::map<Key, std::string> solutions;

        if (!loadResults(RESULTS_FILE, results)) return 1;
        if (!loadSolutions(SOLUTIONS_FILE, solutions)) return 1;

        std::ofstream validationFile("validation.csv");
        std::ofstream errorsFile("validation_errors.csv");

        if (!validationFile || !errorsFile) {
            std::cerr << "Cannot create validation output files.\n";
            return 1;
        }

        const std::string header =
            "instance,family,algorithm,benchmark_status,"
            "validation_status,reported_value,calculated_value,"
            "total_weight,capacity,message\n";

        validationFile << header;
        errorsFile << header;

        std::set<Key> processedResults;
        std::set<Key> processedSolutions;

        size_t totalInstances = 0;
        size_t successful = 0;
        size_t valid = 0;
        size_t invalid = 0;
        size_t missingSolutions = 0;
        size_t unsuccessful = 0;
        size_t missingResults = 0;

        const auto folders = findFolders(DATASET_FOLDER);

        if (folders.empty()) {
            std::cerr << "No knapsack_n folders found.\n";
            return 1;
        }

        std::cout << "Found " << folders.size()
                  << " dataset folders.\n";

        // Same batch/folder order as the benchmark.
        for (const auto& [n, folder] : folders) {
            std::cout << "\nLoading batch: " << folder
                      << " (n=" << n << ")\n";

            // Reuse the original loader. Do not reimplement it.
            std::vector<Instance> batch = loadInstances(folder);

            std::cout << "Loaded " << batch.size()
                      << " instances.\n";

            totalInstances += batch.size();

            // Same family position logic as the benchmark.
            std::map<std::string, int> familyIndex;

            for (const Instance& instance : batch) {
                const int familyPosition = familyIndex[instance.family]++;

                (void)familyPosition;

                for (const Algorithm& algorithm : algorithms) {
                    const Key key = {instance.name, algorithm.name};

                    auto resultIt = results.find(key);

                    if (resultIt == results.end()) {
                        ++missingResults;
                        continue;
                    }

                    processedResults.insert(key);

                    const ResultRow& result = resultIt->second;

                    Validation v;
                    v.instance = instance.name;
                    v.family = instance.family;
                    v.algorithm = algorithm.name;
                    v.benchmarkStatus = result.status;
                    v.capacity = instance.capacity;
                    v.reportedValue = result.value;

                    if (result.status != "ok") {
                        v.validationStatus = "NOT_APPLICABLE";
                        v.message = "Algorithm did not complete successfully";
                        ++unsuccessful;

                        writeValidation(validationFile, v);
                        continue;
                    }

                    ++successful;

                    auto solutionIt = solutions.find(key);

                    // The benchmark saves only one solution per family
                    // in each folder. Other successful rows are expected
                    // to have no solution record.
                    if (solutionIt == solutions.end()) {
                        v.validationStatus = "NOT_SAVED";
                        v.message =
                            "Successful execution; solution was not saved "
                            "by SAVED_SOLUTIONS_PER_FAMILY policy";

                        ++missingSolutions;
                        writeValidation(validationFile, v);
                        continue;
                    }

                    processedSolutions.insert(key);

                    v = validateSolution(
                        instance,
                        result,
                        solutionIt->second
                    );

                    if (v.validationStatus == "VALID") {
                        ++valid;
                    } else {
                        ++invalid;
                        writeValidation(errorsFile, v);
                    }

                    writeValidation(validationFile, v);
                }
            }

            std::cout << "Finished batch n=" << n << ".\n";
        }

        // Detect results referring to instances that were not loaded.
        size_t orphanResults = 0;

        for (const auto& [key, result] : results) {
            if (!processedResults.count(key)) {
                ++orphanResults;
                std::cerr << "WARNING: result not matched to dataset: "
                          << key.first << " / " << key.second << '\n';
            }
        }

        size_t orphanSolutions = 0;

        for (const auto& [key, solution] : solutions) {
            if (!processedSolutions.count(key)) {
                ++orphanSolutions;
                std::cerr << "WARNING: solution not matched to a "
                             "successful dataset result: "
                          << key.first << " / " << key.second << '\n';
            }
        }

        std::ofstream summaryFile("validation_summary.csv");

        if (!summaryFile) {
            std::cerr << "Cannot create validation_summary.csv\n";
            return 1;
        }

        summaryFile << "metric,count\n";
        summaryFile << "folders," << folders.size() << '\n';
        summaryFile << "instances_loaded," << totalInstances << '\n';
        summaryFile << "result_rows," << results.size() << '\n';
        summaryFile << "successful_executions," << successful << '\n';
        summaryFile << "valid_saved_solutions," << valid << '\n';
        summaryFile << "invalid_saved_solutions," << invalid << '\n';
        summaryFile << "successful_without_saved_solution,"
                    << missingSolutions << '\n';
        summaryFile << "unsuccessful_executions," << unsuccessful << '\n';
        summaryFile << "missing_result_rows," << missingResults << '\n';
        summaryFile << "unmatched_result_rows," << orphanResults << '\n';
        summaryFile << "unmatched_solution_rows," << orphanSolutions << '\n';

        std::cout << "\n========== VALIDATION SUMMARY ==========\n";
        std::cout << "Folders processed:             " << folders.size() << '\n';
        std::cout << "Instances loaded:              " << totalInstances << '\n';
        std::cout << "Result rows:                   " << results.size() << '\n';
        std::cout << "Successful executions:         " << successful << '\n';
        std::cout << "Valid saved solutions:         " << valid << '\n';
        std::cout << "Invalid saved solutions:       " << invalid << '\n';
        std::cout << "Successful, solution not saved:" << missingSolutions << '\n';
        std::cout << "Unsuccessful executions:       " << unsuccessful << '\n';
        std::cout << "Missing result rows:           " << missingResults << '\n';
        std::cout << "Unmatched result rows:         " << orphanResults << '\n';
        std::cout << "Unmatched solution rows:       " << orphanSolutions << '\n';

        std::cout << "\nGenerated:\n"
                  << "  validation.csv\n"
                  << "  validation_errors.csv\n"
                  << "  validation_summary.csv\n";

        std::cout << "========================================\n";

        return invalid == 0 &&
               orphanResults == 0 &&
               orphanSolutions == 0 ? 0 : 2;

    } catch (const std::exception& e) {
        std::cerr << "Validation error: " << e.what() << '\n';
        return 1;
    }
}

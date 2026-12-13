#include "knapsack.h"
// =====================================================================
//  Fractional Knapsack - 3 strategies gloutonnes + evaluation experimentale
//  
//
//  Strategie 1 : valeur (profit) la plus grande d'abord
//  Strategie 2 : poids le plus petit d'abord
//  Strategie 3 : meilleur ratio profit/poids d'abord  (optimale)
//

// =====================================================================

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// ---------------------------------------------------------------------
//  Structures de donnees
// ---------------------------------------------------------------------
struct Item {
    int       idx;   // item_index du fichier CSV (1..n)
    long long w;     // poids
    long long p;     // profit (valeur)
};

struct Pick {        // un objet choisi (avec la fraction prise)
    int    idx;
    double frac;     // 1.0 = objet entier, 0 < frac < 1 = objet fractionne
};

struct Result {
    double            value  = 0.0;   // valeur totale obtenue
    double            weight = 0.0;   // poids total utilise
    std::vector<Pick> picks;          // solution (objets + fractions)
};

struct InstanceInfo {
    std::string family;
    int         n = 0;
    int         replicate = 0;
    long long   capacity = 0;
};

enum Strategy { HIGHEST_VALUE = 1, LOWEST_WEIGHT = 2, BEST_RATIO = 3 };

static const char* strategyName(int s) {
    switch (s) {
        case HIGHEST_VALUE: return "S1_highest_value";
        case LOWEST_WEIGHT: return "S2_lowest_weight";
        default:            return "S3_value_weight_ratio";
    }
}

// ---------------------------------------------------------------------
//  Algorithme glouton generique (le tri depend de la strategie)
//  Complexite : O(n log n) (tri) + O(n) (remplissage)  -> O(n log n)
//  Espace     : O(n) (tableau d'indices)
// ---------------------------------------------------------------------
Result greedyFractional(const std::vector<Item>& items, long long W, int strategy) {
    const int n = static_cast<int>(items.size());
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);

    // 1) Tri selon la strategie (departages deterministes)
    switch (strategy) {
        case HIGHEST_VALUE:
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                if (items[a].p != items[b].p) return items[a].p > items[b].p;
                return items[a].w < items[b].w;
            });
            break;
        case LOWEST_WEIGHT:
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                if (items[a].w != items[b].w) return items[a].w < items[b].w;
                return items[a].p > items[b].p;
            });
            break;
        default: // BEST_RATIO : p_a/w_a > p_b/w_b  <=>  p_a*w_b > p_b*w_a (sans flottants)
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                long long lhs = items[a].p * items[b].w;
                long long rhs = items[b].p * items[a].w;
                if (lhs != rhs) return lhs > rhs;
                return items[a].idx < items[b].idx;
            });
            break;
    }

    // 2) Remplissage du sac
    Result res;
    res.picks.reserve(64);
    long long remaining = W;
    double    value     = 0.0;

    for (int k = 0; k < n && remaining > 0; ++k) {
        const Item& it = items[order[k]];
        if (it.w <= remaining) {                       // objet entier
            res.picks.push_back({it.idx, 1.0});
            remaining -= it.w;
            value     += static_cast<double>(it.p);
        } else {                                       // dernier objet : fraction
            double frac = static_cast<double>(remaining) / static_cast<double>(it.w);
            res.picks.push_back({it.idx, frac});
            value    += frac * static_cast<double>(it.p);
            remaining = 0;
        }
    }
    res.value  = value;
    res.weight = static_cast<double>(W - remaining);
    return res;
}

// ---------------------------------------------------------------------
//  Verification d'une solution (poids <= capacite, valeur coherente)
// ---------------------------------------------------------------------
bool verify(const std::vector<Item>& items, long long W, const Result& r) {
    std::unordered_map<int, const Item*> byIdx;
    for (const auto& it : items) byIdx[it.idx] = &it;
    double w = 0.0, v = 0.0;
    for (const auto& pk : r.picks) {
        if (pk.frac < 0.0 || pk.frac > 1.0 + 1e-12) return false;
        auto f = byIdx.find(pk.idx);
        if (f == byIdx.end()) return false;
        w += pk.frac * static_cast<double>(f->second->w);
        v += pk.frac * static_cast<double>(f->second->p);
    }
    return w <= static_cast<double>(W) + 1e-6 &&
           std::abs(v - r.value) <= 1e-6 * std::max(1.0, std::abs(v));
}

// ---------------------------------------------------------------------
//  Lecture CSV
// ---------------------------------------------------------------------
static std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == ',') { out.push_back(cur); cur.clear(); }
        else if (c != '\r' && c != '\n') cur.push_back(c);
    }
    out.push_back(cur);
    return out;
}

static void stripBom(std::string& s) {
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF &&
        (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s.erase(0, 3);
}

// instances_nXXXX.csv : instance_id,family,n,replicate,capacity
static bool loadInstances(const fs::path& file,
                          std::vector<std::string>& order,
                          std::unordered_map<std::string, InstanceInfo>& info) {
    std::ifstream in(file);
    if (!in) return false;
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) { stripBom(line); first = false; continue; }  // en-tete
        if (line.empty()) continue;
        auto f = splitCsv(line);
        if (f.size() < 5) continue;
        InstanceInfo ii;
        ii.family    = f[1];
        ii.n         = std::atoi(f[2].c_str());
        ii.replicate = std::atoi(f[3].c_str());
        ii.capacity  = std::atoll(f[4].c_str());
        order.push_back(f[0]);
        info[f[0]] = ii;
    }
    return true;
}

// ---------------------------------------------------------------------
//  Statistiques agregees
// ---------------------------------------------------------------------
struct Agg {
    long long count = 0;
    double    sumTimeUs = 0.0, sumValue = 0.0, sumGapPct = 0.0, maxGapPct = 0.0;
    long long nOptimal = 0;   // nb d'instances ou la valeur == valeur optimale (S3)
};

// ---------------------------------------------------------------------
//  Affichage d'une solution (pour la demo / soutenance)
// ---------------------------------------------------------------------
static void printSolution(const std::string& id, const InstanceInfo& ii,
                          const std::vector<Item>& items, int s, const Result& r) {
    std::unordered_map<int, const Item*> byIdx;
    for (const auto& it : items) byIdx[it.idx] = &it;
    std::cout << "\n--- " << id << " [" << ii.family << ", n=" << ii.n
              << ", W=" << ii.capacity << "]  " << strategyName(s) << " ---\n";
    std::cout << std::left << std::setw(8) << "item" << std::setw(8) << "poids"
              << std::setw(8) << "profit" << std::setw(12) << "fraction"
              << "contribution\n";
    for (const auto& pk : r.picks) {
        const Item* it = byIdx[pk.idx];
        std::cout << std::left << std::setw(8) << pk.idx << std::setw(8) << it->w
                  << std::setw(8) << it->p << std::setw(12) << std::fixed
                  << std::setprecision(6) << pk.frac
                  << pk.frac * static_cast<double>(it->p) << "\n";
    }
    std::cout << "Valeur totale = " << std::fixed << std::setprecision(4) << r.value
              << " | Poids utilise = " << r.weight << " / " << ii.capacity << "\n";
}

// ---------------------------------------------------------------------
//  Traitement d'un dossier knapsack_nXXXX
// ---------------------------------------------------------------------
struct Context {
    int         reps = 5;
    std::string showId;
    bool        showMode = false;
    bool        showFound = false;
    bool        allSolutions = false;   // --all-solutions : toutes les instances
    std::ofstream resultsCsv, solutionsCsv;
    std::map<std::string, Agg> agg;  // cle : n|famille|strategie
};

static void processInstance(Context& ctx, const std::string& id, const InstanceInfo& ii,
                            const std::vector<Item>& items, int nFolder) {
    if (items.empty()) return;

    Result res[4];
    double timeUs[4] = {0, 0, 0, 0};

    for (int s = 1; s <= 3; ++s) {
        // mesure : moyenne sur 'reps' executions (tri + remplissage inclus)
        double total = 0.0;
        volatile double sink = 0.0;
        for (int r = 0; r < ctx.reps; ++r) {
            auto t0 = Clock::now();
            Result tmp = greedyFractional(items, ii.capacity, s);
            auto t1 = Clock::now();
            total += std::chrono::duration<double, std::micro>(t1 - t0).count();
            sink = sink + tmp.value;
            if (r == 0) res[s] = std::move(tmp);
        }
        (void)sink;
        timeUs[s] = total / ctx.reps;
    }

    const double best = res[BEST_RATIO].value;   // S3 = optimum du fractionnaire

    for (int s = 1; s <= 3; ++s) {
        double gap = (best > 0.0) ? (best - res[s].value) / best * 100.0 : 0.0;
        if (gap < 0.0 && gap > -1e-9) gap = 0.0;
        bool ok = verify(items, ii.capacity, res[s]);
        bool isOpt = std::abs(res[s].value - best) <= 1e-9 * std::max(1.0, best);

        ctx.resultsCsv << id << ',' << ii.family << ',' << nFolder << ','
                       << ii.replicate << ',' << ii.capacity << ',' << strategyName(s)
                       << ',' << std::fixed << std::setprecision(6) << res[s].value << ','
                       << res[s].weight << ',' << res[s].picks.size() << ','
                       << std::setprecision(3) << timeUs[s] << ','
                       << std::setprecision(6) << gap << ',' << (ok ? 1 : 0) << '\n';

        // agregats : par (n, famille) et par n (famille = ALL)
        for (const std::string& fam : {ii.family, std::string("ALL")}) {
            Agg& a = ctx.agg[std::to_string(nFolder) + "|" + fam + "|" + strategyName(s)];
            a.count++;
            a.sumTimeUs += timeUs[s];
            a.sumValue  += res[s].value;
            a.sumGapPct += gap;
            a.maxGapPct  = std::max(a.maxGapPct, gap);
            if (isOpt) a.nOptimal++;
        }

        // solutions detaillees : 1er replicat de chaque famille (ou toutes avec --all-solutions)
        if (ctx.allSolutions || ii.replicate == 1) {
            for (const auto& pk : res[s].picks)
                ctx.solutionsCsv << id << ',' << ii.family << ',' << nFolder << ','
                                 << strategyName(s) << ',' << pk.idx << ','
                                 << std::fixed << std::setprecision(8) << pk.frac << '\n';
        }
    }

    if (ctx.showMode && id == ctx.showId) {
        ctx.showFound = true;
        for (int s = 1; s <= 3; ++s) printSolution(id, ii, items, s, res[s]);
        std::cout << "\nComparaison : S1 = " << std::fixed << std::setprecision(4)
                  << res[1].value << " | S2 = " << res[2].value
                  << " | S3 (optimal) = " << res[3].value << "\n";
    }
}

static bool processFolder(Context& ctx, const fs::path& dir, int nFolder) {
    const std::string tag = dir.filename().string().substr(9);   // "n0010"
    fs::path instFile  = dir / ("instances_" + tag + ".csv");
    fs::path itemsFile = dir / ("items_" + tag + ".csv");

    std::vector<std::string> order;
    std::unordered_map<std::string, InstanceInfo> info;
    if (!loadInstances(instFile, order, info)) {
        std::cerr << "[!] Impossible de lire " << instFile << "\n";
        return false;
    }
    std::ifstream in(itemsFile);
    if (!in) {
        std::cerr << "[!] Impossible de lire " << itemsFile << "\n";
        return false;
    }

    // Lecture en flux : les lignes d'une meme instance sont consecutives
    std::string line, curId;
    std::vector<Item> items;
    bool first = true;
    long long done = 0;

    auto flush = [&]() {
        if (curId.empty()) return;
        auto f = info.find(curId);
        if (f != info.end()) {
            processInstance(ctx, curId, f->second, items, nFolder);
            ++done;
        }
        items.clear();
    };

    while (std::getline(in, line)) {
        if (first) { stripBom(line); first = false; continue; }  // en-tete
        if (line.empty()) continue;
        auto f = splitCsv(line);
        if (f.size() < 4) continue;
        if (f[0] != curId) { flush(); curId = f[0]; }
        items.push_back({std::atoi(f[1].c_str()),
                         std::atoll(f[2].c_str()),     // weight
                         std::atoll(f[3].c_str())});   // profit
    }
    flush();

    std::cerr << "  n=" << nFolder << " : " << done << " instances traitees\n";
    return true;
}

// ---------------------------------------------------------------------
//  main
// ---------------------------------------------------------------------
int main(int argc, char** argv) {
    fs::path root = R"(C:\Users\idirb\Desktop\PROJET_VS_CODE\PROJET_ALGO\GROS_PROJET\knapsack_dataset_students)";
    fs::path outDir = ".";
    int onlyN = -1;
    Context ctx;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if      (a == "--reps" && i + 1 < argc) ctx.reps = std::max(1, std::atoi(argv[++i]));
        else if (a == "--out"  && i + 1 < argc) outDir = argv[++i];
        else if (a == "--n"    && i + 1 < argc) onlyN = std::atoi(argv[++i]);
        else if (a == "--all-solutions")       ctx.allSolutions = true;
        else if (a == "--show" && i + 1 < argc) { ctx.showId = argv[++i]; ctx.showMode = true; }
        else if (a.rfind("--", 0) != 0)         root = a;
    }

    if (!fs::exists(root)) {
        std::cerr << "Dossier introuvable : " << root << "\n";
        return 1;
    }
    fs::create_directories(outDir);

    // Decouverte des dossiers knapsack_nXXXX, tries par n croissant
    std::vector<std::pair<int, fs::path>> folders;
    for (const auto& e : fs::directory_iterator(root)) {
        if (!e.is_directory()) continue;
        std::string name = e.path().filename().string();
        if (name.rfind("knapsack_n", 0) != 0) continue;
        int n = std::atoi(name.c_str() + 10);
        if (onlyN > 0 && n != onlyN) continue;
        folders.push_back({n, e.path()});
    }
    std::sort(folders.begin(), folders.end());
    if (folders.empty()) { std::cerr << "Aucun dossier knapsack_nXXXX trouve.\n"; return 1; }

    ctx.resultsCsv.open(outDir / "results_greedy.csv");
    ctx.solutionsCsv.open(outDir / "solutions_greedy.csv");
    ctx.resultsCsv << "instance_id,family,n,replicate,capacity,strategy,value,weight_used,"
                      "nb_items_taken,time_us,gap_vs_S3_pct,valid\n";
    ctx.solutionsCsv << "instance_id,family,n,strategy,item_index,fraction\n";

    std::cerr << "Dataset : " << root << "\nRepetitions par mesure : " << ctx.reps << "\n";
    for (const auto& [n, dir] : folders) processFolder(ctx, dir, n);

    // Resume agrege
    std::ofstream sum(outDir / "summary_greedy.csv");
    sum << "n,family,strategy,instances,avg_time_us,avg_value,avg_gap_vs_S3_pct,"
           "max_gap_vs_S3_pct,pct_optimal\n";
    for (const auto& [key, a] : ctx.agg) {
        std::stringstream ss(key);
        std::string n, fam, strat;
        std::getline(ss, n, '|'); std::getline(ss, fam, '|'); std::getline(ss, strat, '|');
        sum << n << ',' << fam << ',' << strat << ',' << a.count << ','
            << std::fixed << std::setprecision(3) << a.sumTimeUs / a.count << ','
            << std::setprecision(4) << a.sumValue / a.count << ','
            << std::setprecision(4) << a.sumGapPct / a.count << ','
            << a.maxGapPct << ','
            << std::setprecision(2) << 100.0 * a.nOptimal / a.count << '\n';
    }

    if (ctx.showMode && !ctx.showFound)
        std::cerr << "Instance " << ctx.showId << " introuvable (utilise --n pour cibler un dossier).\n";

    std::cerr << "\nFichiers generes dans " << fs::absolute(outDir) << " :\n"
              << "  - results_greedy.csv    (une ligne par instance et par strategie)\n"
              << "  - summary_greedy.csv    (moyennes par n / famille / strategie)\n"
              << "  - solutions_greedy.csv  (objets + fractions, "
              << (ctx.allSolutions ? "TOUTES les instances" : "1er replicat de chaque famille") << ")\n";
    return 0;
}

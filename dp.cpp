#include "knapsack.h"
#include <vector>
#include <algorithm>

static long long solve(const Instance& in, int i, int j, std::vector<std::vector<long long>>& memo) {
    if (i == 0) return 0;
    if (memo[i][j] != -1) return memo[i][j];
    long long best = solve(in, i - 1, j, memo);
    long long w = in.items[i - 1].weight;
    long long v = in.items[i - 1].value;
    if (w <= j) {
        best = std::max(best, solve(in, i - 1, j - w, memo) + v);
    }
    memo[i][j] = best;
    return best;
}

Result dpTopDown(const Instance& in) {
    int n = in.items.size();
    int W = in.capacity;
    std::vector<std::vector<long long>> memo(n + 1, std::vector<long long>(W + 1, -1));

    Result res;
    res.value = solve(in, n, W, memo);

    int j = W;
    for (int i = n; i >= 1; i--) {
        if (solve(in, i, j, memo) != solve(in, i - 1, j, memo)) {
            Pick p;
            p.id = in.items[i - 1].id;
            p.fraction = 1.0;
            res.picks.push_back(p);
            j -= in.items[i - 1].weight;
        }
    }
    std::reverse(res.picks.begin(), res.picks.end());
    return res;
}

Result dpBottomUp(const Instance& in) {
    int n = in.items.size();
    int W = in.capacity;
    std::vector<std::vector<long long>> dp(n + 1, std::vector<long long>(W + 1, 0));

    for (int i = 1; i <= n; i++) {
        long long w = in.items[i - 1].weight;
        long long v = in.items[i - 1].value;
        for (int j = 0; j <= W; j++) {
            dp[i][j] = dp[i - 1][j];
            if (w <= j && dp[i - 1][j - w] + v > dp[i][j]) {
                dp[i][j] = dp[i - 1][j - w] + v;
            }
        }
    }

    Result res;
    res.value = dp[n][W];

    int j = W;
    for (int i = n; i >= 1; i--) {
        if (dp[i][j] != dp[i - 1][j]) {
            Pick p;
            p.id = in.items[i - 1].id;
            p.fraction = 1.0;
            res.picks.push_back(p);
            j -= in.items[i - 1].weight;
        }
    }
    std::reverse(res.picks.begin(), res.picks.end());
    return res;
}
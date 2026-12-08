/*
    File: bench.hpp
    Usage: Measure performance of RSA-OAEP/AES-GCM/Hybrid according to standard statistical protocol
*/

#pragma once
#include <string>
#include <vector>

using namespace std;

namespace rsalab {

struct Stats {
    size_t n = 0;
    double mean = 0, median = 0, stddev = 0, ci_lo = 0, ci_hi = 0, min = 0, max = 0;
};

// Mean, median, sample standard deviation (n-1), 95% CI using t-Student distribution
Stats compute_stats(vector<double> samples);
double t_critical_95(size_t df);

// Adaptive ops/block for Hybrid & AES-GCM: targets ~128 MiB/block, clamped to [1, 1000]
// (1000 @ 1 KiB, 128 @ 1 MiB, 1 @ 100 MiB). Never splits/chunks single operations.
int hybrid_block_for(size_t size, int override_block = 0);

struct BenchOptions {
    vector<int> bits{3072, 4096};
    vector<size_t> sizes{1024, 1048576, 104857600};  // 1 KiB, 1 MiB, 100 MiB
    int runs = 100;         // N = 100 independent runs per case (synchronized with scripts/report)
    int keygen_runs = 100;  // number of key generation runs measured
    int rsa_block = 100;    // number of RSA OAEP operations per run (never chunked)
    int hybrid_block = 0;   // 0 = adaptive (~128 MiB/block, [1, 1000]); >0 = fixed ops/block
    double warmup_sec = 1.0;
    double keygen_warmup_sec = 1.0;  // RSA keygen warm-up (>=1 pass; set 0 for cold-start test)

    string what = "all";       // rsa | hybrid | all
    string csv_path;           // empty = do not write CSV
    string hw_json_path;       // empty = do not write hardware.json
    string storage_info;       // optional override (auto-detected on Linux)
    string power_info;         // optional override (auto-detected on Linux)
};

int run_bench(const BenchOptions& opt);

}   // end namespace rsalab
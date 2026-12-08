// Benchmark harness following the lab's performance protocol:
//   warm-up (1-2 s) -> N >= 30 independent timed runs, each of `ops` operations
//   -> mean / median / stddev / 95% CI of throughput (MB/s, 1 MB = 10^6 B) and latency (ms/op).
// Synthetic payloads use a fixed-seed xorshift PRNG (allowed: not key/nonce material);
// keys and IVs always come from the OS CSPRNG.
#pragma once
#include <cstddef>
#include <ostream>
#include <string>
#include <vector>

#include "aes128.hpp"

using namespace std;

namespace aesp {

struct BenchOptions {
  std::vector<std::size_t> sizes = {1u << 20, 100u << 20};  // payload sizes in bytes
  std::vector<Backend> backends = {Backend::SBoxTable, Backend::TTable};
  std::string ref = "all";     // all | openssl | cryptopp | none
  std::size_t runs = 100;      // independent timed runs per case (30-100 recommended)
  double warmup_sec = 1.5;     // 1-2 s per case
  double target_sec = 0.0;     // optional auto-calibrate target seconds when > 0 (0 = deterministic ops)
  std::size_t ops = 0;         // fixed ops per run; 0 = deterministic default_ops_for_size(size) (~16 MiB/run, capped [1,1000])
  bool do_encrypt = true, do_decrypt = true;
  std::string csv_path;        // optional CSV output
};

// Deterministic ops/run protocol targeting ~16 MiB processed per run, clamped to [1, 1000]:
// <=16 KiB -> 1000, 64 KiB -> 256, 1 MiB -> 16, 100 MiB -> 1, 1 GiB -> 1.
std::size_t default_ops_for_size(std::size_t size_bytes);

void run_bench(const BenchOptions& opt, std::ostream& os);

}  // namespace aesp

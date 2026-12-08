#include "include/bench.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <openssl/opensslv.h>

#include "include/hybrid_engine.hpp"
#include "include/key_manager.hpp"
#include "include/json.hpp"
#include "include/rsa_oaep.hpp"
#include "include/utils.hpp"

#ifndef AESP_BUILD_TYPE
#define AESP_BUILD_TYPE "unknown"
#endif
#ifndef AESP_BUILD_FLAGS
#define AESP_BUILD_FLAGS ""
#endif

namespace rsalab {

int hybrid_block_for(std::size_t size, int override_block) {
    if (override_block > 0) return override_block;
    const std::size_t target = std::size_t(128) << 20;
    return static_cast<int>(std::clamp<std::size_t>(target / std::max<std::size_t>(size, 1), 1, 1000));
}

// ---------------- Thống kê ----------------

double t_critical_95(std::size_t df) {
    static const double table[30] = {12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228,
                                     2.201,  2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086,
                                     2.080,  2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042};
    if (df == 0) return 0.0;
    if (df <= 30) return table[df - 1];
    if (df < 40) return 2.042;  // lấy giá trị bảo thủ (cận dưới df)
    if (df < 60) return 2.021;
    if (df < 120) return 2.000;
    return 1.980;
}

Stats compute_stats(std::vector<double> v) {
    Stats s;
    s.n = v.size();
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    s.min = v.front();
    s.max = v.back();
    s.median = (v.size() % 2) ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
    double sum = 0;
    for (double x : v) sum += x;
    s.mean = sum / static_cast<double>(v.size());
    if (v.size() > 1) {
        double acc = 0;
        for (double x : v) acc += (x - s.mean) * (x - s.mean);
        s.stddev = std::sqrt(acc / static_cast<double>(v.size() - 1));
        const double half = t_critical_95(v.size() - 1) * s.stddev / std::sqrt(static_cast<double>(v.size()));
        s.ci_lo = s.mean - half;
        s.ci_hi = s.mean + half;
    } else {
        s.ci_lo = s.ci_hi = s.mean;
    }
    return s;
}

// ---------------- Tiện ích đo ----------------

namespace {

using Clock = std::chrono::steady_clock;

struct Row {
    std::string category, algo, metric, unit;
    int bits = 0;
    std::size_t size = 0;
    int block = 1;
    double warmup_sec = 0.0;
    Stats st;
};

struct SystemMeta {
    std::string os, os_detail, cpu, ram_str, storage, compiler, build_type, compiler_flags, openssl, power_or_gov;
    double ram_gb = 0.0;
    unsigned int hw_threads = 0;
};

std::string read_trimmed_file(const char* path) {
    std::ifstream f(path);
    std::string line;
    if (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
        return line;
    }
    return "";
}

std::string read_first_match(const char* path, const char* key) {
    std::ifstream f(path);
    std::string line;
    const std::string k(key);
    while (std::getline(f, line)) {
        if (line.compare(0, k.size(), k) == 0) {
            const auto pos = line.find(':');
            if (pos != std::string::npos) {
                std::string v = line.substr(pos + 1);
                const auto first = v.find_first_not_of(" \t");
                return first == std::string::npos ? "" : v.substr(first);
            }
        }
    }
    return "";
}

std::string detect_linux_storage() {
#if defined(__linux__)
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<std::string> items;
    if (fs::exists("/sys/block", ec)) {
        for (const auto& entry : fs::directory_iterator("/sys/block", ec)) {
            const std::string name = entry.path().filename().string();
            if (name.rfind("loop", 0) == 0 || name.rfind("ram", 0) == 0 || name.rfind("dm-", 0) == 0) continue;
            const std::string rot = read_trimmed_file((entry.path() / "queue/rotational").string().c_str());
            if (rot.empty()) continue;
            std::string kind = (rot == "0") ? (name.rfind("nvme", 0) == 0 ? "NVMe SSD" : "SSD") : "HDD";
            items.push_back(name + ":" + kind);
        }
    }
    if (!items.empty()) {
        std::sort(items.begin(), items.end());
        std::ostringstream os;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i) os << "; ";
            os << items[i];
        }
        return os.str();
    }
#endif
    return "";
}

SystemMeta collect_system_meta(const BenchOptions& opt) {
    SystemMeta m;
    m.hw_threads = std::thread::hardware_concurrency();
#if defined(_WIN32)
    m.os = "windows";
    m.os_detail = "Windows";
#elif defined(__linux__)
    m.os = "ubuntu";
    m.os_detail = "Linux";
#elif defined(__APPLE__)
    m.os = "macos";
    m.os_detail = "macOS";
#else
    m.os = "unknown";
    m.os_detail = "unknown";
#endif

#if defined(__linux__)
    m.cpu = read_first_match("/proc/cpuinfo", "model name");
    const std::string mem_kb = read_first_match("/proc/meminfo", "MemTotal");
    if (!mem_kb.empty()) {
        try {
            const double kb = std::stod(mem_kb);
            m.ram_gb = std::round((kb / (1024.0 * 1024.0)) * 10.0) / 10.0;
            std::ostringstream rs;
            rs << std::fixed << std::setprecision(1) << m.ram_gb << " GiB";
            m.ram_str = rs.str();
        } catch (...) {}
    }
    m.power_or_gov = read_trimmed_file("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
    m.storage = detect_linux_storage();
#elif defined(_WIN32)
    if (const char* e = std::getenv("PROCESSOR_IDENTIFIER")) m.cpu = e;
    MEMORYSTATUSEX st{};
    st.dwLength = sizeof(st);
    if (GlobalMemoryStatusEx(&st)) {
        m.ram_gb = std::round((static_cast<double>(st.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0)) * 10.0) / 10.0;
        std::ostringstream rs;
        rs << std::fixed << std::setprecision(1) << m.ram_gb << " GiB";
        m.ram_str = rs.str();
    }
#endif

    if (!opt.storage_info.empty()) m.storage = opt.storage_info;
    if (!opt.power_info.empty()) m.power_or_gov = opt.power_info;
    if (m.cpu.empty()) m.cpu = "unknown";
    if (m.ram_str.empty()) m.ram_str = "unknown";
    if (m.storage.empty()) m.storage = "unknown (pass --storage or run scripts/bench)";
    if (m.power_or_gov.empty()) m.power_or_gov = "unknown (pass --power-plan or run scripts/bench)";

#if defined(_MSC_VER)
    m.compiler = "MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    m.compiler = std::string("Clang ") + __clang_version__;
#elif defined(__GNUC__)
    m.compiler = std::string("GCC ") + __VERSION__;
#else
    m.compiler = "unknown";
#endif
    m.build_type = AESP_BUILD_TYPE;
    m.compiler_flags = AESP_BUILD_FLAGS;
    if (m.compiler_flags.empty()) m.compiler_flags = "unknown";
    m.openssl = OpenSSL_version(OPENSSL_VERSION);
    return m;
}

// Dữ liệu tổng hợp với seed cố định (chỉ cho payload, không dùng cho khoá/nonce).
Bytes synthetic_data(std::size_t n) {
    Bytes b(n);
    std::uint64_t x = 0x9E3779B97F4A7C15ull;
    for (std::size_t i = 0; i < n; ++i) {
        x ^= x << 13; x ^= x >> 7; x ^= x << 17;
        b[i] = static_cast<std::uint8_t>(x & 0xFF);
    }
    return b;
}

// Trả về thời gian mỗi thao tác (ms) cho từng lượt. Mỗi lượt chạy `block` thao tác liên tiếp.
template <class F>
std::vector<double> sample_ms(F&& op, double warmup_sec, int runs, int block) {
    if (warmup_sec > 0) {
        const auto t0 = Clock::now();
        do { op(); } while (std::chrono::duration<double>(Clock::now() - t0).count() < warmup_sec);
    }
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(runs));
    for (int r = 0; r < runs; ++r) {
        const auto s = Clock::now();
        for (int b = 0; b < block; ++b) op();
        const auto e = Clock::now();
        out.push_back(std::chrono::duration<double, std::milli>(e - s).count() / block);
    }
    return out;
}

std::vector<double> to_throughput_mbps(const std::vector<double>& ms, std::size_t bytes) {
    std::vector<double> out;
    out.reserve(ms.size());
    for (double m : ms) out.push_back((static_cast<double>(bytes) / 1e6) / (m / 1000.0));
    return out;
}

void add_latency(std::vector<Row>& rows, const std::string& cat, const std::string& algo, int bits,
                 std::size_t size, int block, double warmup_sec, const std::vector<double>& ms) {
    rows.push_back({cat, algo, "latency", "ms/op", bits, size, block, warmup_sec, compute_stats(ms)});
}

void add_throughput(std::vector<Row>& rows, const std::string& cat, const std::string& algo, int bits,
                    std::size_t size, int block, double warmup_sec, const std::vector<double>& ms) {
    rows.push_back({cat, algo, "throughput", "MB/s", bits, size, block, warmup_sec, compute_stats(to_throughput_mbps(ms, size))});
}

std::string size_label(std::size_t n) {
    if (n == 0) return "-";
    if (n % (1u << 20) == 0) return std::to_string(n >> 20) + " MiB";
    if (n % 1024 == 0) return std::to_string(n >> 10) + " KiB";
    return std::to_string(n) + " B";
}

void print_row(const Row& r) {
    std::ostringstream os;
    os << std::left << std::setw(8) << r.category << std::setw(20) << r.algo << std::right << std::setw(6)
       << (r.bits ? std::to_string(r.bits) : "-") << std::setw(10) << size_label(r.size) << std::setw(7) << r.block
       << std::setw(12) << r.metric << std::fixed << std::setprecision(3) << std::setw(12) << r.st.mean << std::setw(12)
       << r.st.median << std::setw(12) << r.st.stddev << "  [" << r.st.ci_lo << ", " << r.st.ci_hi << "] " << r.unit;
    std::cout << os.str() << "\n";
}

void print_system_info(const BenchOptions& opt, const SystemMeta& m) {
    std::cout << "== System & Protocol ==\n"
              << "OS          : " << m.os_detail << "\n"
              << "CPU         : " << m.cpu << "\n"
              << "HW threads  : " << m.hw_threads << "\n"
              << "RAM         : " << m.ram_str << "\n"
              << "Storage     : " << m.storage << "\n"
              << "Compiler    : " << m.compiler << "\n"
              << "Build/Flags : " << m.build_type << " (" << m.compiler_flags << ")\n"
              << "OpenSSL     : " << m.openssl << "\n"
              << "Power/Gov   : " << m.power_or_gov << "\n"
              << "Protocol    : N=" << opt.runs << " runs/case (keygen N=" << opt.keygen_runs << "), "
              << "warm-up=" << opt.warmup_sec << "s (keygen warm-up=" << opt.keygen_warmup_sec << "s), "
              << "RSA ops/block=" << opt.rsa_block << ", Hybrid ops/block="
              << (opt.hybrid_block > 0 ? std::to_string(opt.hybrid_block) : "adaptive(~128 MiB/block, [1,1000])")
              << "\n"
              << "Policy      : Every RSA and Hybrid/AES-GCM op runs on the full unchunked payload (never split).\n"
              << "Throughput  : 1 MB = 10^6 bytes. CI 95% = Student t.\n\n";
}

void ensure_parent_dir(const std::string& path) {
    namespace fs = std::filesystem;
    const fs::path p = fs::u8path(path);
    if (p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
    }
}

void write_csv(const std::string& path, const std::vector<Row>& rows) {
    ensure_parent_dir(path);
    std::ostringstream os;
    os << "category,algo,bits,size_bytes,metric,unit,block,warmup_sec,n,mean,median,stddev,ci95_lo,ci95_hi,min,max\n";
    os << std::setprecision(10);
    for (const Row& r : rows)
        os << r.category << ',' << r.algo << ',' << r.bits << ',' << r.size << ',' << r.metric << ',' << r.unit
           << ',' << r.block << ',' << r.warmup_sec << ',' << r.st.n << ',' << r.st.mean << ',' << r.st.median
           << ',' << r.st.stddev << ',' << r.st.ci_lo << ',' << r.st.ci_hi << ',' << r.st.min << ',' << r.st.max << '\n';
    write_file(path, os.str());
}

void write_hardware_json(const std::string& path, const BenchOptions& opt, const SystemMeta& m) {
    ensure_parent_dir(path);
    using minijson::Value;
    Value root = Value::make_object();
    root.set("os", Value::make_string(m.os));
    root.set("os_detail", Value::make_string(m.os_detail));
    root.set("cpu", Value::make_string(m.cpu));
    root.set("logical_cpus", Value::make_number(static_cast<double>(m.hw_threads)));
    root.set("ram_gb", Value::make_number(m.ram_gb));
    root.set("storage_type", Value::make_string(m.storage));
    root.set("compiler", Value::make_string(m.compiler));
    root.set("build_type", Value::make_string(m.build_type));
    root.set("compiler_flags", Value::make_string(m.compiler_flags));
    root.set("openssl_version", Value::make_string(m.openssl));
    root.set("power_plan_or_governor", Value::make_string(m.power_or_gov));
    root.set("timestamp_utc", Value::make_string(utc_timestamp_iso8601()));

    Value proto = Value::make_object();
    proto.set("runs", Value::make_number(opt.runs));
    proto.set("keygen_runs", Value::make_number(opt.keygen_runs));
    proto.set("rsa_block", Value::make_number(opt.rsa_block));
    proto.set("hybrid_block_policy", Value::make_string(
        opt.hybrid_block > 0 ? "fixed:" + std::to_string(opt.hybrid_block) : "adaptive(~128MiB/block, [1,1000])"));
    proto.set("warmup_sec", Value::make_number(opt.warmup_sec));
    proto.set("keygen_warmup_sec", Value::make_number(opt.keygen_warmup_sec));
    proto.set("unchunked_operations", Value::make_bool(true));
    root.set("protocol", std::move(proto));

    write_file(path, minijson::dump(root, 2) + "\n");
}

}  // namespace

// ---------------- Chạy benchmark ----------------

int run_bench(const BenchOptions& opt) {
    if (opt.runs < 2) throw UsageError("--runs must be >= 2");
    if (opt.what != "rsa" && opt.what != "hybrid" && opt.what != "all") throw UsageError("--what must be rsa|hybrid|all");
    for (int b : opt.bits)
        if (b != 3072 && b != 4096) throw UsageError("--bits must be 3072, 4096 or both");

    const SystemMeta sys = collect_system_meta(opt);
    print_system_info(opt, sys);
    std::vector<Row> rows;
    const bool do_rsa = (opt.what == "rsa" || opt.what == "all");
    const bool do_hybrid = (opt.what == "hybrid" || opt.what == "all");

    std::cout << std::left << std::setw(8) << "cat" << std::setw(20) << "algo" << std::right << std::setw(6) << "bits"
              << std::setw(10) << "size" << std::setw(7) << "block" << std::setw(12) << "metric" << std::setw(12)
              << "mean" << std::setw(12) << "median" << std::setw(12) << "stddev" << "  95% CI\n";

    // ---- AES-256-GCM thuần (không phụ thuộc kích thước khoá RSA) ----
    if (do_hybrid) {
        const Bytes key = random_bytes(kAesKeyLen);
        const Bytes iv = random_bytes(kGcmIvLen);
        for (std::size_t size : opt.sizes) {
            const Bytes pt = synthetic_data(size);
            Bytes tag;
            const Bytes ct = aes256gcm_encrypt(key, iv, {}, pt, tag);
            const int block = hybrid_block_for(size, opt.hybrid_block);

            auto enc = sample_ms([&] { Bytes t; volatile auto sink = aes256gcm_encrypt(key, iv, {}, pt, t).size(); (void)sink; },
                                 opt.warmup_sec, opt.runs, block);
            auto dec = sample_ms([&] { Bytes o; if (!aes256gcm_decrypt(key, iv, {}, ct, tag, o)) throw CryptoError("bench: GCM self-check failed"); },
                                 opt.warmup_sec, opt.runs, block);
            add_latency(rows, "aes", "AES-256-GCM enc", 0, size, block, opt.warmup_sec, enc);
            print_row(rows.back());
            add_throughput(rows, "aes", "AES-256-GCM enc", 0, size, block, opt.warmup_sec, enc);
            print_row(rows.back());
            add_latency(rows, "aes", "AES-256-GCM dec", 0, size, block, opt.warmup_sec, dec);
            print_row(rows.back());
            add_throughput(rows, "aes", "AES-256-GCM dec", 0, size, block, opt.warmup_sec, dec);
            print_row(rows.back());
        }
    }

    for (int bits : opt.bits) {
        const std::string tag = "RSA-" + std::to_string(bits);

        if (do_rsa) {
            // Sinh khoá: warm-up tối thiểu 1 lần (>= keygen_warmup_sec) để ổn định OpenSSL provider/DRBG và xung nhịp CPU.
            auto kg = sample_ms([&] { volatile auto p = generate_rsa_key(bits).get(); (void)p; },
                                opt.keygen_warmup_sec, opt.keygen_runs, 1);
            add_latency(rows, "rsa", tag + " keygen", bits, 0, 1, opt.keygen_warmup_sec, kg);
            print_row(rows.back());
        }

        PKeyPtr key = generate_rsa_key(bits);  // khoá dùng cho các phép đo (ngoài vùng đo thời gian)

        if (do_rsa) {
            const Bytes msg = random_bytes(32);  // ví dụ: một khoá AES-256 được bọc
            const Bytes ct = rsa_oaep_encrypt(key.get(), msg);
            auto enc = sample_ms([&] { volatile auto n = rsa_oaep_encrypt(key.get(), msg).size(); (void)n; },
                                 opt.warmup_sec, opt.runs, opt.rsa_block);
            auto dec = sample_ms([&] { volatile auto n = rsa_oaep_decrypt(key.get(), ct).size(); (void)n; },
                                 opt.warmup_sec, opt.runs, opt.rsa_block);
            add_latency(rows, "rsa", tag + " OAEP enc", bits, msg.size(), opt.rsa_block, opt.warmup_sec, enc);
            print_row(rows.back());
            add_latency(rows, "rsa", tag + " OAEP dec", bits, msg.size(), opt.rsa_block, opt.warmup_sec, dec);
            print_row(rows.back());
        }

        if (do_hybrid) {
            for (std::size_t size : opt.sizes) {
                const Bytes pt = synthetic_data(size);
                const Envelope env = hybrid_encrypt(key.get(), pt);
                const int block = hybrid_block_for(size, opt.hybrid_block);

                auto enc = sample_ms([&] { volatile auto n = hybrid_encrypt(key.get(), pt).ciphertext.size(); (void)n; },
                                     opt.warmup_sec, opt.runs, block);
                auto dec = sample_ms([&] { volatile auto n = hybrid_decrypt(key.get(), env).size(); (void)n; },
                                     opt.warmup_sec, opt.runs, block);
                const std::string name = "Hybrid-" + std::to_string(bits);
                add_latency(rows, "hybrid", name + " enc", bits, size, block, opt.warmup_sec, enc);
                print_row(rows.back());
                add_throughput(rows, "hybrid", name + " enc", bits, size, block, opt.warmup_sec, enc);
                print_row(rows.back());
                add_latency(rows, "hybrid", name + " dec", bits, size, block, opt.warmup_sec, dec);
                print_row(rows.back());
                add_throughput(rows, "hybrid", name + " dec", bits, size, block, opt.warmup_sec, dec);
                print_row(rows.back());
            }
        }
    }

    if (!opt.csv_path.empty()) {
        write_csv(opt.csv_path, rows);
        std::cout << "\nCSV written to " << opt.csv_path << "\n";
    }
    if (!opt.hw_json_path.empty()) {
        write_hardware_json(opt.hw_json_path, opt, sys);
        std::cout << "Hardware metadata written to " << opt.hw_json_path << "\n";
    }
    return 0;
}

}  // namespace rsalab

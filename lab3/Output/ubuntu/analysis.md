# Lab 3 analysis — ubuntu / gcc

Hardware: Intel(R) Core(TM) i7-8565U CPU @ 1.80GHz (8 logical CPUs, 14.8 GB RAM), Linux (GCC 15.2.0, -O3 -DNDEBUG -Wall -Wextra -Wpedantic, OpenSSL 4.0.2 25 Aug 2026, storage: sda(sata/SSD); nvme0n1(nvme/SSD), power/governor: performance)

- RSA-3072: keygen 209.8 ms, encrypt 0.052 ms, decrypt 2.150 ms -> decrypt/encrypt = 41.3x (public exponent 65537 vs full-size private exponent).
- RSA-4096: keygen 672.6 ms, encrypt 0.102 ms, decrypt 5.430 ms -> decrypt/encrypt = 53.4x (public exponent 65537 vs full-size private exponent).
- RSA-4096 / RSA-3072 keygen: 3.21x slower.
- RSA-4096 / RSA-3072 OAEP enc: 1.95x slower.
- RSA-4096 / RSA-3072 OAEP dec: 2.53x slower.

- Hybrid-3072 @ 1 KiB: 0.057 ms vs AES-GCM 0.001 ms (x67.38); throughput 18.0 MB/s vs 1212.5 MB/s.
- Hybrid-3072 @ 1 MiB: 0.465 ms vs AES-GCM 0.336 ms (x1.38); throughput 2268.8 MB/s vs 3258.7 MB/s.
- Hybrid-3072 @ 100 MiB: 127.160 ms vs AES-GCM 102.950 ms (x1.24); throughput 835.9 MB/s vs 1022.3 MB/s.
- Hybrid-4096 @ 1 KiB: 0.089 ms vs AES-GCM 0.001 ms (x105.30); throughput 11.5 MB/s vs 1212.5 MB/s.
- Hybrid-4096 @ 1 MiB: 0.453 ms vs AES-GCM 0.336 ms (x1.35); throughput 2315.9 MB/s vs 3258.7 MB/s.
- Hybrid-4096 @ 100 MiB: 96.797 ms vs AES-GCM 102.950 ms (x0.94); throughput 1084.0 MB/s vs 1022.3 MB/s.

## Tables

### RSA (ms/op)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| RSA-3072 keygen | 3072 | - | 100 | 209.822 | 169.809 | 137.524 | 182.317 | 237.327 | ms/op |
| RSA-3072 OAEP enc | 3072 | 32 B | 100 | 0.052 | 0.052 | 0.002 | 0.052 | 0.052 | ms/op |
| RSA-3072 OAEP dec | 3072 | 32 B | 100 | 2.150 | 2.139 | 0.024 | 2.145 | 2.155 | ms/op |
| RSA-4096 keygen | 4096 | - | 100 | 672.563 | 591.857 | 429.377 | 586.687 | 758.438 | ms/op |
| RSA-4096 OAEP enc | 4096 | 32 B | 100 | 0.102 | 0.100 | 0.010 | 0.100 | 0.104 | ms/op |
| RSA-4096 OAEP dec | 4096 | 32 B | 100 | 5.430 | 5.089 | 0.869 | 5.257 | 5.604 | ms/op |

### AES-GCM / Hybrid latency (ms/op)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| AES-256-GCM enc | 0 | 1 KiB | 100 | 0.001 | 0.001 | 0.000 | 0.001 | 0.001 | ms/op |
| AES-256-GCM dec | 0 | 1 KiB | 100 | 0.001 | 0.001 | 0.000 | 0.001 | 0.001 | ms/op |
| AES-256-GCM enc | 0 | 1 MiB | 100 | 0.336 | 0.351 | 0.070 | 0.322 | 0.350 | ms/op |
| AES-256-GCM dec | 0 | 1 MiB | 100 | 0.389 | 0.390 | 0.008 | 0.387 | 0.390 | ms/op |
| AES-256-GCM enc | 0 | 100 MiB | 100 | 102.950 | 101.525 | 6.595 | 101.631 | 104.269 | ms/op |
| AES-256-GCM dec | 0 | 100 MiB | 100 | 98.212 | 97.759 | 0.964 | 98.019 | 98.405 | ms/op |
| Hybrid-3072 enc | 3072 | 1 KiB | 100 | 0.057 | 0.056 | 0.001 | 0.057 | 0.057 | ms/op |
| Hybrid-3072 dec | 3072 | 1 KiB | 100 | 2.202 | 2.153 | 0.143 | 2.174 | 2.231 | ms/op |
| Hybrid-3072 enc | 3072 | 1 MiB | 100 | 0.465 | 0.454 | 0.039 | 0.457 | 0.473 | ms/op |
| Hybrid-3072 dec | 3072 | 1 MiB | 100 | 5.689 | 3.059 | 13.808 | 2.927 | 8.450 | ms/op |
| Hybrid-3072 enc | 3072 | 100 MiB | 100 | 127.160 | 125.018 | 15.007 | 124.158 | 130.161 | ms/op |
| Hybrid-3072 dec | 3072 | 100 MiB | 100 | 109.882 | 108.739 | 7.657 | 108.350 | 111.413 | ms/op |
| Hybrid-4096 enc | 4096 | 1 KiB | 100 | 0.089 | 0.089 | 0.001 | 0.089 | 0.089 | ms/op |
| Hybrid-4096 dec | 4096 | 1 KiB | 100 | 4.807 | 4.686 | 0.365 | 4.734 | 4.880 | ms/op |
| Hybrid-4096 enc | 4096 | 1 MiB | 100 | 0.453 | 0.454 | 0.003 | 0.452 | 0.453 | ms/op |
| Hybrid-4096 dec | 4096 | 1 MiB | 100 | 4.992 | 4.974 | 0.042 | 4.984 | 5.000 | ms/op |
| Hybrid-4096 enc | 4096 | 100 MiB | 100 | 96.797 | 97.441 | 2.626 | 96.271 | 97.322 | ms/op |
| Hybrid-4096 dec | 4096 | 100 MiB | 100 | 100.829 | 101.921 | 1.576 | 100.514 | 101.144 | ms/op |

### AES-GCM / Hybrid throughput (MB/s)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| AES-256-GCM enc | 0 | 1 KiB | 100 | 1212.490 | 1206.009 | 21.279 | 1208.234 | 1216.746 | MB/s |
| AES-256-GCM dec | 0 | 1 KiB | 100 | 1224.068 | 1231.456 | 18.850 | 1220.298 | 1227.839 | MB/s |
| AES-256-GCM enc | 0 | 1 MiB | 100 | 3258.731 | 2988.496 | 689.059 | 3120.919 | 3396.542 | MB/s |
| AES-256-GCM dec | 0 | 1 MiB | 100 | 2699.356 | 2691.754 | 55.875 | 2688.181 | 2710.531 | MB/s |
| AES-256-GCM enc | 0 | 100 MiB | 100 | 1022.268 | 1032.821 | 59.132 | 1010.441 | 1034.094 | MB/s |
| AES-256-GCM dec | 0 | 100 MiB | 100 | 1067.764 | 1072.614 | 10.265 | 1065.711 | 1069.817 | MB/s |
| Hybrid-3072 enc | 3072 | 1 KiB | 100 | 17.994 | 18.151 | 0.288 | 17.936 | 18.052 | MB/s |
| Hybrid-3072 dec | 3072 | 1 KiB | 100 | 0.467 | 0.476 | 0.025 | 0.462 | 0.471 | MB/s |
| Hybrid-3072 enc | 3072 | 1 MiB | 100 | 2268.757 | 2310.033 | 163.537 | 2236.049 | 2301.464 | MB/s |
| Hybrid-3072 dec | 3072 | 1 MiB | 100 | 323.267 | 342.766 | 86.442 | 305.978 | 340.555 | MB/s |
| Hybrid-3072 enc | 3072 | 100 MiB | 100 | 835.930 | 838.753 | 97.446 | 816.441 | 855.419 | MB/s |
| Hybrid-3072 dec | 3072 | 100 MiB | 100 | 958.596 | 964.309 | 62.872 | 946.022 | 971.171 | MB/s |
| Hybrid-4096 enc | 4096 | 1 KiB | 100 | 11.513 | 11.567 | 0.130 | 11.487 | 11.539 | MB/s |
| Hybrid-4096 dec | 4096 | 1 KiB | 100 | 0.214 | 0.219 | 0.014 | 0.211 | 0.217 | MB/s |
| Hybrid-4096 enc | 4096 | 1 MiB | 100 | 2315.858 | 2311.714 | 17.425 | 2312.373 | 2319.343 | MB/s |
| Hybrid-4096 dec | 4096 | 1 MiB | 100 | 210.065 | 210.823 | 1.744 | 209.716 | 210.414 | MB/s |
| Hybrid-4096 enc | 4096 | 100 MiB | 100 | 1083.968 | 1076.112 | 25.861 | 1078.796 | 1089.140 | MB/s |
| Hybrid-4096 dec | 4096 | 100 MiB | 100 | 1040.210 | 1028.811 | 16.404 | 1036.930 | 1043.491 | MB/s |

### Hybrid overhead
| bits | size | hybrid_ms | aes_gcm_ms | overhead_ms | hybrid_over_aes |
|---|---|---|---|---|---|
| 3072 | 1 KiB | 0.057 | 0.001 | 0.056 | 67.380 |
| 3072 | 1 MiB | 0.465 | 0.336 | 0.129 | 1.382 |
| 3072 | 100 MiB | 127.160 | 102.950 | 24.209 | 1.235 |
| 4096 | 1 KiB | 0.089 | 0.001 | 0.088 | 105.297 |
| 4096 | 1 MiB | 0.453 | 0.336 | 0.116 | 1.346 |
| 4096 | 100 MiB | 96.797 | 102.950 | -6.154 | 0.940 |

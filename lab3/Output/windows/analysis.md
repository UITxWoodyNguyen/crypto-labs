# Lab 3 analysis — windows / msvc

Hardware: Intel64 Family 6 Model 142 Stepping 11, GenuineIntel (8 logical CPUs, 15.8 GB RAM), Windows (MSVC 1951, /O2 /Ob2 /DNDEBUG /W4 /permissive- /utf-8 /MT, OpenSSL 4.0.2 25 Aug 2026, storage: Micron 2450 NVMe 256GB (SSD/NVMe); Lexar SSD NS100 512GB (SSD/SATA), power/governor: 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c  (High performance))

- RSA-3072: keygen 180.6 ms, encrypt 0.075 ms, decrypt 1.924 ms -> decrypt/encrypt = 25.8x (public exponent 65537 vs full-size private exponent).
- RSA-4096: keygen 457.2 ms, encrypt 0.089 ms, decrypt 4.575 ms -> decrypt/encrypt = 51.6x (public exponent 65537 vs full-size private exponent).
- RSA-4096 / RSA-3072 keygen: 2.53x slower.
- RSA-4096 / RSA-3072 OAEP enc: 1.19x slower.
- RSA-4096 / RSA-3072 OAEP dec: 2.38x slower.

- Hybrid-3072 @ 1 KiB: 0.071 ms vs AES-GCM 0.002 ms (x32.97); throughput 14.5 MB/s vs 703.8 MB/s.
- Hybrid-3072 @ 1 MiB: 0.657 ms vs AES-GCM 0.506 ms (x1.30); throughput 1598.8 MB/s vs 2100.9 MB/s.
- Hybrid-3072 @ 100 MiB: 57.760 ms vs AES-GCM 64.466 ms (x0.90); throughput 1819.3 MB/s vs 1646.5 MB/s.
- Hybrid-4096 @ 1 KiB: 0.114 ms vs AES-GCM 0.002 ms (x53.30); throughput 9.0 MB/s vs 703.8 MB/s.
- Hybrid-4096 @ 1 MiB: 0.560 ms vs AES-GCM 0.506 ms (x1.10); throughput 1876.1 MB/s vs 2100.9 MB/s.
- Hybrid-4096 @ 100 MiB: 50.118 ms vs AES-GCM 64.466 ms (x0.78); throughput 2096.5 MB/s vs 1646.5 MB/s.

## Tables

### RSA (ms/op)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| RSA-3072 keygen | 3072 | - | 100 | 180.616 | 157.645 | 114.167 | 157.783 | 203.450 | ms/op |
| RSA-3072 OAEP enc | 3072 | 32 B | 100 | 0.075 | 0.072 | 0.010 | 0.073 | 0.076 | ms/op |
| RSA-3072 OAEP dec | 3072 | 32 B | 100 | 1.924 | 1.867 | 0.167 | 1.891 | 1.958 | ms/op |
| RSA-4096 keygen | 4096 | - | 100 | 457.245 | 404.569 | 284.294 | 400.386 | 514.104 | ms/op |
| RSA-4096 OAEP enc | 4096 | 32 B | 100 | 0.089 | 0.086 | 0.010 | 0.087 | 0.091 | ms/op |
| RSA-4096 OAEP dec | 4096 | 32 B | 100 | 4.575 | 4.410 | 0.760 | 4.423 | 4.727 | ms/op |

### AES-GCM / Hybrid latency (ms/op)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| AES-256-GCM enc | 0 | 1 KiB | 100 | 0.002 | 0.001 | 0.005 | 0.001 | 0.003 | ms/op |
| AES-256-GCM dec | 0 | 1 KiB | 100 | 0.001 | 0.001 | 0.000 | 0.001 | 0.001 | ms/op |
| AES-256-GCM enc | 0 | 1 MiB | 100 | 0.506 | 0.484 | 0.070 | 0.493 | 0.520 | ms/op |
| AES-256-GCM dec | 0 | 1 MiB | 100 | 0.554 | 0.547 | 0.044 | 0.545 | 0.563 | ms/op |
| AES-256-GCM enc | 0 | 100 MiB | 100 | 64.466 | 61.401 | 8.440 | 62.778 | 66.154 | ms/op |
| AES-256-GCM dec | 0 | 100 MiB | 100 | 61.837 | 59.876 | 9.289 | 59.979 | 63.694 | ms/op |
| Hybrid-3072 enc | 3072 | 1 KiB | 100 | 0.071 | 0.071 | 0.001 | 0.070 | 0.071 | ms/op |
| Hybrid-3072 dec | 3072 | 1 KiB | 100 | 1.841 | 1.832 | 0.152 | 1.811 | 1.871 | ms/op |
| Hybrid-3072 enc | 3072 | 1 MiB | 100 | 0.657 | 0.660 | 0.028 | 0.651 | 0.663 | ms/op |
| Hybrid-3072 dec | 3072 | 1 MiB | 100 | 2.520 | 2.442 | 0.286 | 2.463 | 2.577 | ms/op |
| Hybrid-3072 enc | 3072 | 100 MiB | 100 | 57.760 | 58.596 | 2.627 | 57.235 | 58.286 | ms/op |
| Hybrid-3072 dec | 3072 | 100 MiB | 100 | 57.272 | 55.787 | 5.406 | 56.191 | 58.353 | ms/op |
| Hybrid-4096 enc | 4096 | 1 KiB | 100 | 0.114 | 0.113 | 0.009 | 0.112 | 0.116 | ms/op |
| Hybrid-4096 dec | 4096 | 1 KiB | 100 | 4.221 | 4.120 | 0.525 | 4.116 | 4.326 | ms/op |
| Hybrid-4096 enc | 4096 | 1 MiB | 100 | 0.560 | 0.562 | 0.019 | 0.556 | 0.563 | ms/op |
| Hybrid-4096 dec | 4096 | 1 MiB | 100 | 4.179 | 4.190 | 0.107 | 4.157 | 4.200 | ms/op |
| Hybrid-4096 enc | 4096 | 100 MiB | 100 | 50.118 | 50.071 | 2.289 | 49.660 | 50.576 | ms/op |
| Hybrid-4096 dec | 4096 | 100 MiB | 100 | 55.036 | 54.759 | 1.930 | 54.650 | 55.422 | ms/op |

### AES-GCM / Hybrid throughput (MB/s)
| algo | bits | size | n | mean | median | stddev | ci95_lo | ci95_hi | unit |
|---|---|---|---|---|---|---|---|---|---|
| AES-256-GCM enc | 0 | 1 KiB | 100 | 703.819 | 750.687 | 232.004 | 657.418 | 750.220 | MB/s |
| AES-256-GCM dec | 0 | 1 KiB | 100 | 905.725 | 912.819 | 79.101 | 889.904 | 921.545 | MB/s |
| AES-256-GCM enc | 0 | 1 MiB | 100 | 2100.925 | 2167.111 | 227.805 | 2055.363 | 2146.486 | MB/s |
| AES-256-GCM dec | 0 | 1 MiB | 100 | 1904.075 | 1917.099 | 138.304 | 1876.414 | 1931.736 | MB/s |
| AES-256-GCM enc | 0 | 100 MiB | 100 | 1646.506 | 1707.745 | 157.924 | 1614.921 | 1678.090 | MB/s |
| AES-256-GCM dec | 0 | 100 MiB | 100 | 1716.295 | 1751.252 | 142.666 | 1687.762 | 1744.828 | MB/s |
| Hybrid-3072 enc | 3072 | 1 KiB | 100 | 14.522 | 14.524 | 0.269 | 14.469 | 14.576 | MB/s |
| Hybrid-3072 dec | 3072 | 1 KiB | 100 | 0.559 | 0.559 | 0.039 | 0.551 | 0.567 | MB/s |
| Hybrid-3072 enc | 3072 | 1 MiB | 100 | 1598.845 | 1589.275 | 68.914 | 1585.062 | 1612.628 | MB/s |
| Hybrid-3072 dec | 3072 | 1 MiB | 100 | 420.897 | 429.329 | 42.664 | 412.364 | 429.430 | MB/s |
| Hybrid-3072 enc | 3072 | 100 MiB | 100 | 1819.295 | 1789.504 | 86.682 | 1801.959 | 1836.632 | MB/s |
| Hybrid-3072 dec | 3072 | 100 MiB | 100 | 1844.071 | 1879.596 | 142.305 | 1815.610 | 1872.532 | MB/s |
| Hybrid-4096 enc | 4096 | 1 KiB | 100 | 9.025 | 9.100 | 0.608 | 8.903 | 9.146 | MB/s |
| Hybrid-4096 dec | 4096 | 1 KiB | 100 | 0.246 | 0.249 | 0.028 | 0.240 | 0.252 | MB/s |
| Hybrid-4096 enc | 4096 | 1 MiB | 100 | 1876.143 | 1864.643 | 65.012 | 1863.141 | 1889.145 | MB/s |
| Hybrid-4096 dec | 4096 | 1 MiB | 100 | 251.103 | 250.279 | 6.398 | 249.824 | 252.383 | MB/s |
| Hybrid-4096 enc | 4096 | 100 MiB | 100 | 2096.489 | 2094.199 | 94.771 | 2077.535 | 2115.443 | MB/s |
| Hybrid-4096 dec | 4096 | 100 MiB | 100 | 1907.581 | 1914.877 | 66.933 | 1894.194 | 1920.967 | MB/s |

### Hybrid overhead
| bits | size | hybrid_ms | aes_gcm_ms | overhead_ms | hybrid_over_aes |
|---|---|---|---|---|---|
| 3072 | 1 KiB | 0.071 | 0.002 | 0.068 | 32.967 |
| 3072 | 1 MiB | 0.657 | 0.506 | 0.151 | 1.297 |
| 3072 | 100 MiB | 57.760 | 64.466 | -6.705 | 0.896 |
| 4096 | 1 KiB | 0.114 | 0.002 | 0.112 | 53.297 |
| 4096 | 1 MiB | 0.560 | 0.506 | 0.053 | 1.105 |
| 4096 | 100 MiB | 50.118 | 64.466 | -14.347 | 0.777 |

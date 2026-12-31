# Decompression benchmarks

Run `bun benchmark.ts '<archive-url>'` to add or update this machine's CPU section.
The archive is downloaded once over IPv4 and loaded into memory before each trial.
Times include decoding, startup and output buffering; download, file reads and hash validation are excluded.
Compare sections using the same input and measurement method.

## AMD Ryzen 7 5800X 8-Core Processor

> [!NOTE]
> Measured before the WASM decoder and the marker scan became faster (2026-12-31), so the bzip2-codec rows understate the current version.

Measurement: preloaded input, download/file reads and SHA-256 validation excluded. Includes decoder startup, streaming and output buffering.

Updated: 2026-09-16T16:33:26.385Z. linux x64, Bun 1.4.2; 16 hardware threads, codec auto concurrency 16. Explicit concurrency 1 and bzip2 runs are single-threaded.
Revision: `45cd5e58def2`. 3 successful trial(s) per decoder. Source host: `replay187.valve.net`.
Input: 220,127,546 compressed bytes → 321,837,400 output bytes.
Input SHA-256: `ff3a48e9a72f338784023ad81291b87583058dbb1a47df1027799b35e3c7fe3d`. Output SHA-256: `8c79250cc0e4d90ae076a022c0802f312a6058f05beddcff65de883d16214f02`.

| Decoder                  | Median time | Output throughput |  Observed range |
| ------------------------ | ----------: | ----------------: | --------------: |
| bzip2                    |    12.910 s |        24.93 MB/s | 12.872–13.214 s |
| bzip2-codec (JS, 1)      |     9.816 s |        32.79 MB/s |   9.619–9.898 s |
| bzip2-codec (WASM, 1)    |     9.054 s |        35.55 MB/s |   9.027–9.149 s |
| lbzip2                   |     0.889 s |       361.92 MB/s |   0.854–0.910 s |
| bzip2-codec (JS, auto)   |     1.548 s |       207.87 MB/s |   1.521–1.609 s |
| bzip2-codec (WASM, auto) |     1.055 s |       305.07 MB/s |   1.023–1.090 s |

## Apple M1

> [!NOTE]
> Measured before the WASM decoder and the marker scan became faster (2026-12-31), so the bzip2-codec rows understate the current version.

Measurement: preloaded input, download/file reads and SHA-256 validation excluded. Includes decoder startup, streaming and output buffering.

Updated: 2026-09-16T12:12:30.863Z. darwin arm64, Bun 1.4.2; 8 hardware threads, codec auto concurrency 8. Explicit concurrency 1 and bzip2 runs are single-threaded.
Revision: `b1feab8a4f4c`. 3 successful trial(s) per decoder. Source host: `replay187.valve.net`.
Input: 220,127,546 compressed bytes → 321,837,400 output bytes.
Input SHA-256: `ff3a48e9a72f338784023ad81291b87583058dbb1a47df1027799b35e3c7fe3d`. Output SHA-256: `8c79250cc0e4d90ae076a022c0802f312a6058f05beddcff65de883d16214f02`.

| Decoder                  | Median time | Output throughput |  Observed range |
| ------------------------ | ----------: | ----------------: | --------------: |
| bzip2                    |    10.453 s |        30.79 MB/s | 10.443–10.470 s |
| bzip2-codec (JS, 1)      |     9.590 s |        33.56 MB/s |   9.587–9.619 s |
| bzip2-codec (WASM, 1)    |     7.949 s |        40.49 MB/s |   7.948–7.971 s |
| lbzip2                   |     1.565 s |       205.66 MB/s |   1.558–1.581 s |
| bzip2-codec (JS, auto)   |     2.367 s |       135.98 MB/s |   2.328–2.402 s |
| bzip2-codec (WASM, auto) |     1.759 s |       182.97 MB/s |   1.746–1.802 s |

## Intel(R) Core(TM) Ultra 9 275HX

Measurement: preloaded input, download/file reads and SHA-256 validation excluded. Includes decoder startup, streaming and output buffering.

Updated: 2026-12-31T15:02:49.276Z. linux x64 (WSL2), Bun 1.5.0; 24 hardware threads, codec auto concurrency 24. Explicit concurrency 1 and bzip2 runs are single-threaded.
Revision: `6ca9ef750759` (working tree has changes: the faster WASM decoder and marker scan). 3 successful trial(s) per decoder. Source host: `replay187.valve.net`.
Input: 220,127,546 compressed bytes → 321,837,400 output bytes.
Input SHA-256: `ff3a48e9a72f338784023ad81291b87583058dbb1a47df1027799b35e3c7fe3d`. Output SHA-256: `8c79250cc0e4d90ae076a022c0802f312a6058f05beddcff65de883d16214f02`.

| Decoder                  | Median time | Output throughput |  Observed range |
| ------------------------ | ----------: | ----------------: | --------------: |
| bzip2                    |    11.467 s |        28.07 MB/s | 11.350–11.624 s |
| bzip2-codec (JS, 1)      |     8.093 s |        39.77 MB/s |   7.997–8.109 s |
| bzip2-codec (WASM, 1)    |     4.217 s |        76.31 MB/s |   4.214–4.273 s |
| lbzip2                   |     0.565 s |       569.47 MB/s |   0.526–0.640 s |
| bzip2-codec (JS, auto)   |     0.957 s |       336.22 MB/s |   0.945–0.982 s |
| bzip2-codec (WASM, auto) |     0.434 s |       740.80 MB/s |   0.422–0.510 s |

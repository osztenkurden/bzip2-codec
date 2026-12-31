# Embedded codec sources

The main and `/wasm` entries embed [lbzip2 at revision 724352c](https://github.com/kjn/lbzip2/tree/724352c0495904ab16e33817fae85b262f319318).
`vendor/encode.c` includes a local eight-byte MTF optimization using `i64` operations
without SIMD; other vendored files are unmodified.

The decoder takes only the inverse-transform setup from lbzip2 (`decode()` in
`vendor/decode.c`). The rest is written for WASM, without SIMD:

- `symbols.c` reads the block header and decodes Huffman codes and the move-to-front
  list. The first eight entries of that list are kept in a 64-bit integer.
- `output.c` follows the inverse transform along eight chains at once, so that their
  memory loads overlap, then undoes the run-length encoding and computes the CRC
  eight bytes at a time.
- `bridge.c` exports the block interface. It rejects whatever it cannot decode, and
  the JavaScript decoder then produces the result or the error.

Because of that fallback, a decoder bug can look like mere slowness. The tests in
`test/wasm.test.ts` therefore compare the block decoders directly.

Upstream copyright notices and [GPL-3.0-or-later](vendor/COPYING) are retained.
The C adapters are GPL-3.0. This directory is included in the corresponding source
archive for each GitHub release, rather than in the npm package. See [NOTICE](../NOTICE)
for instructions to obtain the source matching an npm package version.

## Rebuild

To rebuild from a repository checkout, install Clang with its WASM backend and `wasm-ld`, then run:

```sh
bun run build:wasm
bun run build
```

Set `CLANG` to override the compiler. To rebuild one target, run
`bun wasm/build.ts encoder` or `bun wasm/build.ts decoder`.

| Target  | Binary         | Embedded copy               | Build manifest       | Fixed linear memory |
| ------- | -------------- | --------------------------- | -------------------- | ------------------: |
| Encoder | `encoder.wasm` | `src/wasm/encoder-bytes.ts` | `encoder-build.json` |               8 MiB |
| Decoder | `decoder.wasm` | `src/wasm/bytes.ts`         | `build.json`         |              16 MiB |

Manifests record the compiler, flags, binary digest and C/header dependency hashes.
CI publishes the committed bytes and does not compile them, so build with the compiler
named in the manifest: a rebuild from unchanged sources is then byte-identical. The
decoder uses Clang 22.1.8 as packaged by Arch Linux.
Rebuild after C/header changes. Ordinary package builds verify the hashes and use
the embedded bytes without Clang.

## Test

Check the optimized MTF against a scalar oracle using the same Clang toolchain:

```sh
bun wasm/check-mtf.ts
```

See [Contributing](../CONTRIBUTING.md) for codec and package tests, and
[Compression internals](COMPRESSION.md) for the encoder lifecycle and workers.

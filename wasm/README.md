# Embedded codec sources

The main and `/wasm` entries embed an encoder and a decoder for single bzip2 blocks,
written in C without SIMD or host imports. Both share `format.h` (format limits, CRC)
and `runtime.c` (the few C library functions they need).

Encoder:

- `encoder.c` applies the run-length encoding while it collects a block, then turns the
  sorted block into move-to-front indices and Huffman codes. The first eight
  list entries are kept in a 64-bit integer. Code lengths of all six tables are added at
  once when choosing one for a group.
- `sort.c` sorts the rotations of a block. libsais sorts suffixes instead; both orders
  agree when the text is the smallest of its own rotations, so the block is rotated first.
- `libsais/` is an unmodified copy of [libsais](https://github.com/IlyaGrebnov/libsais)
  2.12.3 (commit 9dfb327).

Decoder:

- `symbols.c` reads the block header and decodes Huffman codes and the move-to-front list.
- `output.c` inverts the transform along eight chains at once, so that their memory loads
  overlap, then undoes the run-length encoding and computes the CRC eight bytes at a time.
- `decoder.c` exports the block interface. It rejects whatever it cannot decode, and the
  JavaScript decoder then produces the result or the error. This includes randomized
  blocks, which bzip2 has not written since 1999.

Because of that fallback, a decoder bug can look like mere slowness. The tests in
`test/wasm.test.ts` therefore compare the block decoders directly.

The C sources are under [MPL-2.0](../LICENSE), except libsais, which is under
[Apache-2.0](libsais/LICENSE). See [NOTICE](../NOTICE).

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
named in the manifest: a rebuild from unchanged sources is then byte-identical. Both
targets use Clang 22.1.8 as packaged by Arch Linux.
Rebuild after C/header changes. Ordinary package builds verify the hashes and use
the embedded bytes without Clang.

## Test

See [Contributing](../CONTRIBUTING.md) for codec and package tests, and
[Compression internals](COMPRESSION.md) for the encoder lifecycle and workers.

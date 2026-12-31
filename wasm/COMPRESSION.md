# Compression internals

The main and `/wasm` entries use [`encoder.c`](encoder.c). It is freestanding, with no
host imports and 8 MiB of fixed linear memory. See [build instructions](README.md) for
its parts and the generated artifacts.

## Block lifecycle

Each stream or worker has a private encoder instance; the compiled WASM module is
cached. It exposes input staging, collection status, output and CRC:

1. Call `init` with `blockSize * 100000` bytes. At level 9 a block holds 899,700 bytes,
   which leaves room for the spare selectors described below.
2. Stage up to 64 KiB and call `collect`, retaining unconsumed input and RLE state
   across calls. Input chunks do not define block boundaries.
3. For a full or final nonempty block, call `encode`.
4. Copy the output into JS-owned buffers before resetting the encoder for reuse.

JS combines the block CRCs into the member CRC. The engine emits a `BZhN` header,
ordered blocks and an end marker. Empty input produces a valid empty member without
encoding a block.

WASM blocks end at a byte boundary and are concatenated as they are: up to seven spare
selectors, one bit each, fill the last byte. Decoders ignore selectors that no group uses.
JS workers instead return exact bit lengths for bit-level assembly. Each backend
produces identical single/parallel output for the same input and block size;
JS and WASM archives may differ.

## Streams and scheduling

The shared compression factory handles options, stream adapters and buffer
collection for both backends. Engines expose `push`, `finish` and `close`.
Async buffer helpers feed bounded slices through the stream and collect output.

Cooperative compression checks its accumulated work budget after each input slice
and finalization. Work carries across writes and excludes downstream idle time.
A block's encoding remains synchronous. Scheduling options and defaults are in the
[API reference](../README.md#execution-options).

## Workers and snapshots

The calling thread collects blocks; workers sort and encode them. At most twice
the worker count is outstanding, including completed results awaiting ordered
emission. Collection yields periodically. Completion, failure and cancellation
release encoder state and close the pool.

- JS tasks transfer RLE bytes and a block CRC.
- WASM tasks transfer a 20-byte header plus the collected RLE bytes. The header
  records block size, length, CRC and RLE state. Workers restore these fields into
  their own workspace; snapshots contain no pointers or sorting data.
- Worker scripts are embedded and loaded from Blob URLs.

See [Contributing](../CONTRIBUTING.md) for regression, interoperability, package
and benchmark commands.

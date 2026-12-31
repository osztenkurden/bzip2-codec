import assert from 'node:assert/strict';
import { test } from 'node:test';
import * as js from '../src/js.ts';
import * as wasm from '../src/wasm/index.ts';
import { decodeStandaloneBlock } from '../src/codec/decoder.ts';
import { RANDOM_NUMBERS } from '../src/format/randomization.ts';
import { tryDecodeBlock } from '../src/wasm/block.ts';

const sample = Buffer.from('QlpoOTFBWSZTWeopNX0AAAJTgAAQQAAEACJgDAAgADEGTEEBkeoEPEnfEAvF3JFOFCQ6ik1fQA==', 'base64');
const hash = (bytes: Uint8Array) => Buffer.from(bytes).toString('base64');
const outcome = (decode: typeof js.decompress, bytes: Uint8Array, options?: js.DecompressOptions) => {
	try {
		return { output: hash(decode(bytes, options)) };
	} catch (error) {
		assert.ok(error instanceof js.BzipError);
		return { code: error.code };
	}
};

test('WASM exposes the same API and actually decodes a block', () => {
	assert.deepEqual(Object.keys(wasm).sort(), Object.keys(js).sort());
	assert.equal(wasm.BzipError, js.BzipError);
	assert.notEqual(wasm.compress, js.compress);
	assert.ok(tryDecodeBlock(sample.subarray(4), 0, 900000, Infinity));
	assert.deepEqual(wasm.decompress(sample), js.decompress(sample));
});

test('WASM synchronous decoding preserves errors, concatenation and output limits', () => {
	for (let end = 0; end < sample.length; end++)
		assert.deepEqual(
			outcome(wasm.decompress, sample.subarray(0, end)),
			outcome(js.decompress, sample.subarray(0, end))
		);
	for (const bytes of [sample, Buffer.concat([sample, sample]), Buffer.concat([sample, Buffer.from('trailing')])]) {
		for (const options of [
			{},
			{ concatenated: false },
			{ trailingData: 'ignore' as const },
			{ maxOutputBytes: 13 },
			{ maxOutputBytes: 14 }
		])
			assert.deepEqual(outcome(wasm.decompress, bytes, options), outcome(js.decompress, bytes, options));
	}
	for (let bit = 32; bit < sample.length * 8; bit++) {
		const bytes = Uint8Array.from(sample);
		bytes[bit >>> 3]! ^= 1 << (bit & 7);
		assert.deepEqual(outcome(wasm.decompress, bytes), outcome(js.decompress, bytes));
	}
});

const random = (seed: number) => (limit: number) => {
	seed ^= seed << 13;
	seed ^= seed >>> 17;
	seed ^= seed << 5;
	return (seed >>> 0) % limit;
};

const decodeJsBlock = (block: Uint8Array, limit: number) => {
	try {
		return decodeStandaloneBlock(
			block,
			0,
			900000,
			limit,
			new Uint32Array(900000),
			code => new js.BzipError(code, code)
		);
	} catch {
		return undefined;
	}
};

/** Calls the block decoders directly: through the public API, a rejection by WASM would fall back to JS unnoticed. */
const compareBlock = (block: Uint8Array, limit = Infinity) => {
	const expected = decodeJsBlock(block, limit);
	const actual = tryDecodeBlock(block, 0, 900000, limit);
	if (actual !== undefined) {
		assert.ok(expected, 'only WASM accepts the block');
		assert.equal(actual.storedCrc, expected.storedCrc);
		assert.equal(actual.endPosition, expected.endPosition);
		assert.equal(Buffer.compare(actual.output, expected.output), 0);
	}
	return { js: expected !== undefined, wasm: actual !== undefined };
};

test('WASM and JS decode the same blocks', () => {
	const next = random(1);
	const noise = Uint8Array.from({ length: 899000 }, () => next(256));
	const inputs: Record<string, Uint8Array> = {
		// The WASM decoder starts to follow several chains at 4096 bytes and cuts them every 512.
		...Object.fromEntries(
			[1, 2, 511, 513, 4095, 4096, 4097, 4608, 899000].map(n => [`noise ${n}`, noise.subarray(0, n)])
		),
		// Their transform consists of many equal, separate chains.
		...Object.fromEntries([2, 3, 512, 4096, 5000].map(n => [`period ${n}`, noise.map((_, i) => noise[i % n]!)])),
		text: Uint8Array.from({ length: 700000 }, () => 97 + Math.min(next(26), next(26), next(26))),
		'every byte': Uint8Array.from({ length: 300000 }, (_, i) => (i * 7919) >>> 5),
		// Runs of 1 to 600 bytes, many of them across the 1 MiB output windows.
		runs: (() => {
			const bytes = new Uint8Array(4000000);
			for (let i = 0; i < bytes.length;) bytes.fill(next(3), i, (i += 1 + next(next(4) ? 6 : 600)));
			return bytes;
		})(),
		'one run': new Uint8Array(3000000).fill(42)
	};
	for (const [name, raw] of Object.entries(inputs)) {
		const block = js.compress(raw).subarray(4);
		assert.deepEqual(compareBlock(block), { js: true, wasm: true }, name);
		assert.deepEqual(compareBlock(block, raw.length), { js: true, wasm: true }, name);
		assert.deepEqual(compareBlock(block, raw.length - 1), { js: false, wasm: false }, name);
	}
});

test('WASM and JS decode randomized blocks', () => {
	const expand = (encoded: Uint8Array) => {
		const bytes: number[] = [];
		for (let i = 0, run = 0; i < encoded.length; i++) {
			run = i > 0 && encoded[i] === encoded[i - 1] && run > 0 ? run + 1 : 1;
			bytes.push(encoded[i]!);
			if (run < 4 || ++i === encoded.length) continue;
			for (let count = encoded[i]!; count > 0; count--) bytes.push(encoded[i - 1]!);
			run = 0;
		}
		return Uint8Array.from(bytes);
	};
	// Randomization applies to the run-length encoded block, so start from that form. `long` consists of runs
	// and decodes to more than JS keeps in memory while validating, which makes it decode the block twice.
	const short = (_: unknown, i: number) => (i * 6 + (i >>> 9)) & 255;
	const long = (_: unknown, i: number) => (i % 5 === 4 ? 240 : (Math.floor(i / 5) % 50) * 4);
	for (const [length, value] of [
		[100, short],
		[616, short],
		[617, short],
		[618, short],
		[5000, short],
		[600000, short],
		[50000, long]
	] as const) {
		const encoded = Uint8Array.from({ length }, value);
		const randomized = encoded.slice();
		for (let at = RANDOM_NUMBERS[0]! - 2, i = 1; at < length; at += RANDOM_NUMBERS[i++ & 511]!)
			randomized[at]! ^= 1;
		const raw = expand(encoded);
		const block = js.compress(expand(randomized)).slice(4);
		block.set(js.compress(raw).subarray(10, 14), 6);
		block[10]! |= 0x80;
		assert.deepEqual(compareBlock(block), { js: true, wasm: true }, `${length} bytes`);
		assert.equal(Buffer.compare(tryDecodeBlock(block, 0, 900000, Infinity)!.output, raw), 0);
	}
});

test('WASM never accepts a damaged block that JS rejects', () => {
	const next = random(2);
	let rejected = 0;
	let left = 0;
	for (const alphabet of [2, 5, 30, 256]) {
		const raw = Uint8Array.from({ length: 5000 }, () => Math.min(next(alphabet), next(alphabet)));
		const block = js.compress(raw).subarray(4);
		for (let round = 0; round < 150; round++) {
			const damaged = block.slice(0, next(4) ? block.length : next(block.length));
			// Half of the damage goes to the header and the code tables.
			for (let flips = 1 + next(3); flips-- && damaged.length;)
				damaged[next(round & 1 ? Math.min(damaged.length, 120) : damaged.length)]! ^= 1 << next(8);
			const accepted = compareBlock(damaged);
			if (!accepted.js) rejected++;
			// Blocks with an incomplete but unused code table are left to JS.
			else if (!accepted.wasm) left++;
		}
	}
	assert.ok(rejected > 500);
	assert.ok(left < 10);
});

for (const concurrency of [1, 2]) {
	test(
		`WASM streaming with concurrency ${concurrency} handles fragmented input and expanded output`,
		{ skip: concurrency > 1 && typeof Worker !== 'function' },
		async () => {
			for (const raw of [
				new Uint8Array(2400000).fill(42),
				Uint8Array.from({ length: 320000 }, (_, i) => (i * 31 + (i >>> 8)) & 255)
			]) {
				const encoded = js.compress(raw, { blockSize: 1 });
				let offset = 0;
				const source = new ReadableStream<Uint8Array>({
					pull(controller) {
						if (offset === encoded.length) return controller.close();
						controller.enqueue(encoded.subarray(offset, offset + 997));
						offset = Math.min(offset + 997, encoded.length);
					}
				});
				const output = new Uint8Array(
					await new Response(
						source.pipeThrough(
							wasm.createDecompressionStream({
								...(concurrency === 1 ? { yieldAfterMs: 0 } : { concurrency }),
								maxOutputBytes: raw.length
							})
						)
					).arrayBuffer()
				);
				assert.deepEqual(output, raw);
				assert.deepEqual(wasm.decompress(encoded), raw);
			}
		}
	);
	test(
		`WASM concurrency ${concurrency} rejects bad CRC before emitting output`,
		{ skip: concurrency > 1 && typeof Worker !== 'function' },
		async () => {
			const bad = Uint8Array.from(sample);
			bad[10]! ^= 1;
			let emitted = 0;
			await assert.rejects(
				new Blob([bad])
					.stream()
					.pipeThrough(wasm.createDecompressionStream({ concurrency }))
					.pipeTo(
						new WritableStream({
							write(chunk) {
								emitted += chunk.length;
							}
						})
					),
				(e: unknown) => e instanceof js.BzipError && e.code === 'BLOCK_CRC_MISMATCH'
			);
			assert.equal(emitted, 0);
		}
	);
}

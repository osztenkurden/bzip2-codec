import {
	BLOCK_MARKER_HIGH,
	BLOCK_MARKER_LOW,
	STREAM_END_MARKER_HIGH,
	STREAM_END_MARKER_LOW
} from '../format/constants.ts';

export type MarkerKind = 'block' | 'end';

export interface Marker {
	/** Bit position of the first marker bit, relative to the scanned array. */
	readonly bit: number;
	readonly kind: MarkerKind;
}

/**
 * Bytes a scanner must have past a candidate byte to verify a 48-bit marker that
 * starts up to seven bits before the byte boundary.
 */
export const MARKER_SCAN_LOOKAHEAD = 6;

/**
 * Flags every 16-bit window found 0 to 31 bits after the start of a marker, indexed by its two bytes
 * as a `Uint16Array` reads them. Only 0.1% of random positions pass this filter.
 */
const CANDIDATES = /* @__PURE__ */ (() => {
	const candidates = new Uint8Array(1 << 16);
	const window = new Uint8Array(2);
	const word = new Uint16Array(window.buffer);

	for (const [high, low] of [
		[BLOCK_MARKER_HIGH, BLOCK_MARKER_LOW],
		[STREAM_END_MARKER_HIGH, STREAM_END_MARKER_LOW]
	] as const) {
		const bytes = [high >>> 16, high >>> 8, high, low >>> 16, low >>> 8, low].map(byte => byte & 0xff);
		for (let bit = 0; bit < 32; bit++) {
			const index = bit >>> 3;
			const bits = ((bytes[index]! << 16) | (bytes[index + 1]! << 8) | bytes[index + 2]!) >>> (8 - (bit & 7));
			window[0] = bits >>> 8;
			window[1] = bits;
			candidates[word[0]!] = 1;
		}
	}
	return candidates;
})();

const read24 = (bytes: Uint8Array, bit: number): number => {
	// Bit positions exceed the Int32 range in buffers of 256 MiB and more, so divide instead of shifting.
	const index = Math.floor(bit / 8);
	const word = (bytes[index]! << 24) | (bytes[index + 1]! << 16) | (bytes[index + 2]! << 8) | bytes[index + 3]!;
	return (word << (bit % 8)) >>> 8;
};

/** Kept apart from the rare verification so that the JIT compiles nothing but this loop. */
const nextCandidate = (words: Uint16Array, index: number): number => {
	const end = words.length;
	while (index < end && CANDIDATES[words[index]!] === 0) index += 2;
	return index;
};

/**
 * Finds the first bzip2 block or end-of-stream marker that starts at or after `minimumBit`
 * and can be fully verified within `bytes`. Scanning begins at `fromByte`; any marker whose
 * first byte boundary lies before it must already have been reported.
 *
 * A 48-bit marker covers at least five whole bytes, so one of any four neighbouring 16-bit
 * windows lies inside it. Looking at every fourth byte position is therefore enough.
 */
export const findMarker = (bytes: Uint8Array, fromByte: number, minimumBit: number): Marker | undefined => {
	const last = bytes.length * 8 - 48;
	if (last < 0) return undefined;

	const minimum = Math.max(minimumBit, fromByte * 8 - 7);
	// A Uint16Array has to start at an even offset; `skew` is the byte skipped for that.
	const skew = bytes.byteOffset & 1;
	const words = new Uint16Array(bytes.buffer, bytes.byteOffset + skew, (bytes.length - skew) >>> 1);

	for (let word = (fromByte - skew + 1) >>> 1; (word = nextCandidate(words, word)) < words.length; word += 2) {
		const windowBit = (word * 2 + skew) * 8;
		const stop = Math.min(windowBit, last);
		for (let bit = Math.max(minimum, windowBit - 31); bit <= stop; bit++) {
			const high = read24(bytes, bit);
			if (high === BLOCK_MARKER_HIGH) {
				if (read24(bytes, bit + 24) === BLOCK_MARKER_LOW) return { bit, kind: 'block' };
			} else if (high === STREAM_END_MARKER_HIGH) {
				if (read24(bytes, bit + 24) === STREAM_END_MARKER_LOW) return { bit, kind: 'end' };
			}
		}
	}
	return undefined;
};

# Changelog

## [2.1.0](https://github.com/osztenkurden/bzip2-codec/compare/v2.0.2...v2.1.0) (2026-12-31)


### Features

* relicense under MPL-2.0 and compress up to twice as fast ([#15](https://github.com/osztenkurden/bzip2-codec/issues/15)) ([ec3adb8](https://github.com/osztenkurden/bzip2-codec/commit/ec3adb8db28fa5695087354fa22070e719b32403))

## [2.0.2](https://github.com/osztenkurden/bzip2-codec/compare/v2.0.1...v2.0.2) (2026-12-31)


### Bug Fixes

* decode randomized blocks correctly with the JavaScript decoder ([f161ce8](https://github.com/osztenkurden/bzip2-codec/commit/f161ce897ecf9dc5b1efe4c1ca72cbd2b73ebd2f))


### Performance Improvements

* decode about 1.7 times as fast with WASM ([f161ce8](https://github.com/osztenkurden/bzip2-codec/commit/f161ce897ecf9dc5b1efe4c1ca72cbd2b73ebd2f))

## [2.0.1](https://github.com/osztenkurden/bzip2-codec/compare/v2.0.0...v2.0.1) (2026-09-17)


### Bug Fixes

* improve tree shaking and deduplicate embedded WASM ([5976c77](https://github.com/osztenkurden/bzip2-codec/commit/5976c77d7b22267775da2a84590549a260bc1c20))

## [2.0.0](https://github.com/osztenkurden/bzip2-codec/compare/v1.3.1...v2.0.0) (2026-09-17)


### ⚠ BREAKING CHANGES

* the main import now requires WebAssembly for decoding. Use bzip2-codec/js in environments without WebAssembly support.

### Features

* add CLI and default decompression to WASM ([#12](https://github.com/osztenkurden/bzip2-codec/issues/12)) ([0bc5689](https://github.com/osztenkurden/bzip2-codec/commit/0bc5689475755a3805796683935a245b14caa6fe))


### Bug Fixes

* fail on malformed input ([f310631](https://github.com/osztenkurden/bzip2-codec/commit/f31063149d8774df4ed6addbd070251a3cc52300))

## [1.3.1](https://github.com/osztenkurden/bzip2-codec/compare/v1.3.0...v1.3.1) (2026-09-14)


### Performance Improvements

* decoding improvements ([d780c5f](https://github.com/osztenkurden/bzip2-codec/commit/d780c5fb2348d54a7afc529e0578dfc81f271279))

## [1.3.0](https://github.com/osztenkurden/bzip2-codec/compare/v1.2.1...v1.3.0) (2026-09-12)


### Features

* added wasm version for improved performance ([b731f13](https://github.com/osztenkurden/bzip2-codec/commit/b731f1391dea79681261f1864b70bd8b2937f56b))

## [1.2.1](https://github.com/osztenkurden/bzip2-codec/compare/v1.2.0...v1.2.1) (2026-09-12)


### Bug Fixes

* move worker to blob url ([86fba3d](https://github.com/osztenkurden/bzip2-codec/commit/86fba3d2ac8b81341ae3e20070914f474b67ee53))

## [1.2.0](https://github.com/osztenkurden/bzip2-codec/compare/v1.1.1...v1.2.0) (2026-09-12)


### Features

* add concurency ([adf9569](https://github.com/osztenkurden/bzip2-codec/commit/adf9569fe076bcf06a83877ee8a4cb0f62e64098))

## [1.1.1](https://github.com/osztenkurden/bzip2-codec/compare/v1.1.0...v1.1.1) (2026-09-09)


### Performance Improvements

* optimize decompression MTF and CRC processing ([#4](https://github.com/osztenkurden/bzip2-codec/issues/4)) ([88357d1](https://github.com/osztenkurden/bzip2-codec/commit/88357d15bd6e1f23b3eb3df240b24d921aa7f91d))

## [1.1.0](https://github.com/osztenkurden/bzip2-codec/compare/v1.0.1...v1.1.0) (2026-08-25)


### Features

* added optional yielding after specified time ([99bc2b1](https://github.com/osztenkurden/bzip2-codec/commit/99bc2b11c09cf9ef0f2feb1525d3fb9594f9ca99))
* improve decompression speeds (~x2.35) ([fdc8a02](https://github.com/osztenkurden/bzip2-codec/commit/fdc8a02a9eb85337f41d6d51e90933adac1785c7))

## [1.0.1](https://github.com/osztenkurden/bzip2-codec/compare/v1.0.0...v1.0.1) (2026-08-25)


### Bug Fixes

* deploy cache ([d94ed45](https://github.com/osztenkurden/bzip2-codec/commit/d94ed453159adeda398a5fa23ad8d7671b3f7027))

## 1.0.0 (2026-08-25)


### Features

* init commit ([12d66d6](https://github.com/osztenkurden/bzip2-codec/commit/12d66d69c2f31e26edfc0bbb2b30bbb20aa28d66))


### Bug Fixes

* license ([216437c](https://github.com/osztenkurden/bzip2-codec/commit/216437c2baf4684c8e74dc5775b21d978318061b))

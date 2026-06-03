# Phase 3 validation

Criteria for **done** and safe to merge into `main`. Aligns with [roadmap Phase 3](../roadmap.md#phase-3--compressionhandler-read-path).

## Build

- [x] `premake5 gmake` succeeds (system libs or documented `ZSTD_ROOT` / `ZLIB_ROOT`).
- [x] `make -C build config=debug_macosx64` builds library + tests without errors.
- [x] New handler sources in `premake5.lua` (via `src/**.cpp` glob); Phase 0–2 tests still pass.

## Automated tests

- [x] `./bin/Debug/tests` — all pass (51 cases, 314 assertions; last verified locally).
- [x] **Generated zstd read** — `CompressionHandler zstd read_all matches generated plaintext`.
- [x] **Generated gzip read** — `CompressionHandler gzip read_all`.
- [x] **Chunked `read(span)`** — `CompressionHandler chunked read matches read_all` (37-byte buffer); `CompressionHandler gzip chunked read matches read_all` (41-byte buffer).
- [x] **`read_all()`** — chunked concatenation matches `read_all` for zstd and gzip (same cases as above).
- [x] **EOF** — `CompressionHandler EOF returns zero bytes without throw`.
- [x] **Missing file** — `CompressionHandler open missing file throws system_error`.
- [x] **Corrupt / truncated compressed input** — `CompressionHandler corrupt compressed input throws`.
- [x] **Invalid state** — `CompressionHandler read before open returns NotOpen`; `read_all` before open throws `CodecError`.
- [x] **Max decompressed cap** — `read_all throws when decompressed size exceeds max_decompress_size`; chunked `read` throws after delivering exactly the cap.
- [x] **Codec selection** — `Auto` on `.zst`/`.gz` (read_all cases); `explicit codec overrides extension`; `Auto requires known extension` on `.bin`.

## API and scope checks

- [x] **`CompressionHandler`** (read mode) composes **`StorageBackend`** (default **`LocalFileBackend`**) + **decompress session** (`compression_handler.cpp`).
- [x] **Injected backend** — `CompressionHandler injected MemoryReadBackend`.
- [x] **`read(std::span<std::byte>)`**, **`read(char*, len)`**, and **`read_all()`** in `compression_handler.hpp`; EOF / `NotOpen` / decompress throws documented in header comments.
- [x] **Max decompressed size** — `ReadOptions::max_decompress_size` (default 100 MiB); cap from `SessionOutputBuffer` on open (`decompressed_limit.max_capacity()`); env overrides options (`session output buffer env overrides ReadOptions-style max` in `codec_test.cpp`).
- [x] **No write API** on handler.
- [x] Experimental header links to `specs/2026-06-02_compression-handler-read-path/`.
- [x] No committed compressed binaries; plaintext generated in tests.
- [x] **Empty input** — `CompressionHandler empty zstd round-trip`.

## Code quality

- [x] RAII: destructor / `close()` end session and close backend; exception path in `close()` cleans up.
- [x] No seek API on handler.
- [x] No duplicate `MAXIMUM_OUTPUT_BUFFER_SIZE` parsing in `compression_handler.cpp` (only `SessionOutputBuffer`).
- [x] Hot path copies `consume()` span directly to caller buffer; `pending_plain_` only for spillover / `finish()` tail.

## Merge readiness

- [x] [requirements.md](./requirements.md) — decisions confirmed (Option C read API, backend injection, in-test fixtures).
- [x] Spec trio matches implemented behavior (incl. direct `consume` → `dest`, 100 MiB default cap).
- [ ] PR description references `specs/2026-06-02_compression-handler-read-path/` and lists validation checklist results.
- [x] [roadmap.md](../roadmap.md) Phase 3 marked complete.

## Manual spot-check (optional)

- [x] Optional: temp compressed fixtures written by tests/benchmark; verifiable with `zstd -d` / `gunzip -c` (`benchmarks/read_throughput.cpp` uses CLI pipe baseline).
- [ ] Debugger walkthrough of backend → `feed` → handler read on chunked test.

## Not covered by automated tests (acceptable for Phase 3)

- Write path and CLI round-trip of handler-created files (Phase 4).
- `read_all()` over max cap via `MAXIMUM_OUTPUT_BUFFER_SIZE` env on handler (options cap tested; env override on handler optional).
- Remote/range backends beyond injection hook (Phase 8).
- Windows / Linux CI (Phase 6).
- Formal performance regression in CI (`benchmarks/read_throughput.cpp` is manual/local).

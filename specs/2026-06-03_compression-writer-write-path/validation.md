# Phase 4 validation

Criteria for **done** and safe to merge into `main`. Aligns with [roadmap Phase 4](../roadmap.md#phase-4--write-path).

## Build

- [x] `premake5 gmake` succeeds (system libs or documented `ZSTD_ROOT` / `ZLIB_ROOT`).
- [x] `make -C build config=debug_macosx64` builds library + tests without errors.
- [x] `compression_writer.cpp` included in library target (via `src/**.cpp` glob); Phase 0–3 tests still pass.

## Automated tests

- [x] `./bin/Debug/tests` — all pass (63 cases, 969 assertions; last verified locally).
- [x] **Writer + reader zstd round-trip** — `CompressionWriter zstd round-trip via CompressionReader`.
- [x] **Writer + reader gzip round-trip** — `CompressionWriter gzip round-trip via CompressionReader`.
- [x] **Chunked `write`** — `CompressionWriter chunked write matches write_all`; `CompressionWriter gzip chunked write matches write_all`.
- [x] **Empty stream** — `CompressionWriter empty zstd round-trip`.
- [x] **Flush threshold** — `CompressionWriter flush threshold produces multiple backend writes` (gzip, `compressed_flush_size = 1`, `MemoryWriteBackend`).
- [x] **Final flush on `close`** — round-trip cases prove valid frame epilogue.
- [x] **Codec selection** — `Auto` on `.zst`/`.gz` (round-trip cases); `explicit codec overrides extension`; `Auto requires known extension`.
- [ ] **Missing / bad open** — not covered by dedicated writer test (same `LocalFileBackend` / `system_error` as Phase 1; optional).
- [x] **Not open** — `CompressionWriter write before open returns NotOpen`.
- [x] **Injected backend** — `MemoryWriteBackend` in flush-threshold test.

## API and scope checks

- [x] **`CompressionWriter`** only (no write API on `CompressionReader`).
- [x] **`write(std::span<const std::byte>)`** and **`write(const char*, len)`** in `compression_writer.hpp`; `write_all` implemented.
- [x] **Buffered flush** at `WriteOptions::compressed_flush_size` (default 64 KiB); remainder on **`close()`**.
- [x] **`StorageBackend` injection** with default **`LocalFileBackend`**.
- [x] **No** `WriteOptions` compression level fields in Phase 4.
- [x] **No** handler-level `max_uncompressed_size` cap.
- [x] Experimental header links to `specs/2026-06-03_compression-writer-write-path/`.
- [x] No committed compressed binaries in git.
- [x] Verification is **in-library** writer → reader round-trip (CLI tools optional only).

## Code quality

- [x] RAII: destructor / `close()` finish compress session, flush buffer, close backend.
- [x] Exception safety: `close()` catch path resets session and closes backend before rethrow.
- [x] No seek API on writer.
- [x] Codec `feed`/`consume`/`finish` used consistently with Phase 2 session semantics.

## Merge readiness

- [x] [requirements.md](./requirements.md) — decisions confirmed (separate writer, buffered flush, round-trip tests, no plaintext cap).
- [x] Spec trio matches implemented behavior.
- [ ] PR description references `specs/2026-06-03_compression-writer-write-path/` and lists validation checklist results.
- [x] [roadmap.md](../roadmap.md) Phase 4 marked complete.

## Manual spot-check (optional)

- [ ] Temp output from a test decompressed with `zstd -d` / `gunzip -t`.
- [ ] Debugger walkthrough: `write` → `feed` → buffer full → `backend.write` → `close` tail.

## Not covered by automated tests (acceptable for Phase 4)

- Dedicated writer open-missing-path test (inherits `LocalFileBackend` behavior).
- Mandatory CLI round-trip in CI.
- zstd compression level configuration.
- Public `flush()` without close.
- Remote backends (Phase 8).
- Windows / Linux CI (Phase 6).
- Write throughput benchmark (Phase 7).

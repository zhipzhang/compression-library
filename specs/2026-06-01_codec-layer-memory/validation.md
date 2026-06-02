# Phase 2 validation

Criteria for **done** and safe to merge into `main`. Aligns with [roadmap Phase 2](../roadmap.md#phase-2--codec-layer-memory).

## Build

- [x] `premake5 gmake` succeeds (system libs or documented `ZSTD_ROOT` / `ZLIB_ROOT`).
- [x] `make -C build config=debug_macosx64` builds library + tests without errors.
- [x] Targets link **libzstd** and **zlib**; Phase 0 smoke test still passes.

## Automated tests

- [x] `./bin/Debug/tests` (or documented path) — all pass.
- [x] **zstd one-shot round-trip** — byte-identical after compress/decompress.
- [x] **gzip one-shot round-trip** — same.
- [x] **Chunked compress** — ≥2 `feed` calls before `finish` for **each** codec; decompress recovers original.
- [x] **Empty input** — zstd and gzip round-trip empty buffers.
- [x] **Corrupt input** — decompress throws for zstd and gzip (random garbage).
- [x] **Truncated decompress** — partial valid compressed stream throws on `finish` / one-shot `decompress` (zstd and gzip).
- [x] **Invalid session state** — at least one test (e.g. `feed` after `finish` without new session).
- [x] **Incremental consume** — per codec, compress and decompress: multi-`feed`, `consume(size)` between feeds, copied spans + `finish()` tail match one-shot (`codec_test.cpp`: `* incremental consume matches one-shot *`).

## API and scope checks

- [x] `ZstdCodec` and `GzipCodec` expose **session** (`begin_*`, `feed`, `finish`) and **one-shot** `compress` / `decompress`.
- [x] **`consume(size)`** returns **`std::span<const std::byte>`** at the read cursor (length ≤ `size`), advances read cursor, throws when no session is active (`* consume without session throws` + incremental consume tests).
- [x] **`finish()`** copies all remaining unconsumed bytes into **`std::vector<std::byte>`** after flush (incremental tests concatenate `consume` copies + `finish()` tail vs one-shot).
- [x] Chunk input uses **`std::span<const std::byte>`**; **`finish()`** / one-shot return **`std::vector<std::byte>`**; incremental output via **`consume(size)`** is **`std::span<const std::byte>`**.
- [x] Experimental headers; no `CompressionHandler`; no backend/file I/O in codec API.
- [x] Failures use **exceptions**; no silent success on corrupt or truncated data.
- [x] Env-var dependency override documented (`README.md`: `ZSTD_ROOT`, `ZLIB_ROOT`); works when vars are set (spot-check optional — not automated in CI).

## Session output buffer (implementation detail)

- [x] Max capacity / `MAXIMUM_OUTPUT_BUFFER_SIZE` enforcement (`session output buffer enforces max capacity`, env var tests).
- [x] Doubling growth and initial-capacity floor (`session output buffer grows by doubling`, `first grow uses initial floor`).

## Code quality

- [x] New sources in `premake5.lua`; artifacts gitignored.
- [x] zstd/zlib contexts cleaned up on all paths (RAII).

## Merge readiness

- [x] Spec trio matches implemented behavior (including **`consume()`**, 2× growth + constructor initial).
- [ ] PR description references `specs/2026-06-01_codec-layer-memory/` and lists validation checklist results.
- [x] Roadmap Phase 2 marked complete (`specs/roadmap.md`).

## Manual spot-check (optional)

- [ ] Chunked session in debugger matches test behavior.
- [ ] CLI decompress of written files — **not** required until Phase 3+ file integration.

## Not covered by automated tests (acceptable for Phase 2)

- `consume` / `feed` after `finish` beyond the existing `feed` after `finish` case.
- `ZSTD_ROOT` / `ZLIB_ROOT` build paths in CI (documented; local spot-check).

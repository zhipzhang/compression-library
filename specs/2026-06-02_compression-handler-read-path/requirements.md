# Phase 3 — `CompressionHandler` read path

**Roadmap:** [Phase 3 — `CompressionHandler` read path](../roadmap.md#phase-3--compressionhandler-read-path)  
**Branch:** `phase-3/compression-handler-read-path`  
**Date:** 2026-06-02

## Goal

Introduce **`CompressionHandler`** in **read-only** mode: compose **`StorageBackend`** (local file by default) with a **decompress session** (`ZstdCodec` / `GzipCodec`), expose a **sequential read API** over decompressed plaintext, and verify via tests that use **in-test generated** compressed data with known plaintext.

Write path, public API polish, and remote backends remain later phases.

## In scope

- **`CompressionHandler`** for **read** mode only:
  - Open a local **`.zst`** or **`.gz`** file (path + codec selection per decisions below).
  - **Sequential reads:** `IoResult read(std::span<std::byte>)` plus **`read_all()`** → `std::vector<std::byte>` (Option C — see [Read API](#read-api)).
  - **Close** / RAII: end decompress session and backend; no resource leaks.
- **`StorageBackend` injection** with **`LocalFileBackend`** as the default when the caller does not supply a backend.
- Wire **backend read loop** → **`feed`** compressed chunks → expose plaintext via handler read API (may use codec **`consume`** internally).
- **Tests:** generate compressed bytes in setup (`ZstdCodec` / `GzipCodec`); read through handler; assert **byte-identical** known plaintext (no committed `.zst` / `.gz` binaries in git).
- **Experimental public header** (e.g. `include/compression_reader/compression_handler.hpp`) with stability banner.
- **doctest** coverage for zstd and gzip read paths, EOF, and error cases (missing file, corrupt/truncated stream).

## Out of scope (this phase)

- **Write** / compress-on-close (Phase 4).
- **Seek**, tell, or random access in compressed streams.
- **PIMPL** / single-header polish (Phase 5).
- **CI matrix** (Phase 6).
- CLI interoperability tests for **written** files (Phase 4).

## Decisions (confirmed)

| Topic | Choice |
|-------|--------|
| Backend wiring | Handler uses **`StorageBackend`** via injection; **default** implementation is **`LocalFileBackend`** when caller does not supply a backend (factory, overload, or default argument — exact signature finalized with read API). Enables test doubles without changing codec code. |
| Open / construction | Prefer **`open(path, options, backend?)`** on a default-constructed handler; **`close()`** ends session. Backend parameter optional → use internal or stack **`LocalFileBackend`**. |
| Codec selection | **`Auto`** infers from **`.zst`** / **`.gz`** only. If extension is **missing or ambiguous**, caller must pass an **explicit** codec enum (`Zstd` \| `Gzip`). When both explicit enum and extension are present, **explicit wins** (document in header). Unknown extension with `Auto` alone → **throw** with clear message. |
| Golden fixtures | **Generate in tests** via `ZstdCodec` / `GzipCodec`; **no** committed binary blobs in git. Expected plaintext kept in test logic (≥1 KiB pattern; optional empty variant). |
| Corrupt / truncated stream | **Throw** from `read()` or `close()` when decompress detects error (**fail loudly**). **`std::system_error`** on backend open/close failures (Phase 1). |
| Handler instance rules | **Non-copyable**; movable if implementation allows; one active open session per instance until `close`. |
| Handler read API | **Option C:** `IoResult read(std::span<std::byte> dest)` — copy up to `dest.size()` decompressed bytes; short read + `IoError::Ok` at EOF (`bytes == 0`). **`std::vector<std::byte> read_all()`** — read entire decompressed stream in one call (loops `read` internally). |
| `read_all()` size limit | **`ReadOptions::max_decompress_size`** defaults to **100 MiB** (`kDefaultMaxDecompressSize`); explicit **0** means no options cap (env or unlimited). **`MAXIMUM_OUTPUT_BUFFER_SIZE`** env **overrides** when set. Handler reads the resolved cap from a **`SessionOutputBuffer`** instance (`max_capacity()`). Env parsing lives only in `SessionOutputBuffer`. |
| Internal compressed read chunk size | Default **64 KiB** per backend `read` in the decompress loop; overridable via `ReadOptions` (optional field). |

## Design notes

### Composition

```
StorageBackend  --read(compressed)-->  feed  -->  ZstdCodec | GzipCodec (decompress session)
                                                    consume / buffer  -->  handler  -->  caller
```

- On **open (read):** open backend `FileOpenMode::Read`, `begin_decompress()` on selected codec.
- **Read loop:** fill caller buffer from (a) buffered plaintext not yet delivered, else (b) read more compressed bytes from backend, `feed`, drain plaintext via `consume` / internal buffer until caller buffer full or EOF.
- **EOF:** backend returns short read (0 bytes) with `Ok`; then `finish()` decompress session when no compressed input remains; subsequent handler reads return 0 bytes (document behavior).
- **Close:** `finish()` if session still active (or idempotent no-op), then `backend.close()`.

### Codec selection

| Extension | `Auto` behavior |
|-----------|-----------------|
| `.zst` | zstd |
| `.gz` | gzip |
| none / other | caller must set **explicit** `Zstd` or `Gzip`; `Auto` alone → **throw** |

When both explicit enum and extension are present, **explicit wins**.

### Backend injection (default local)

```cpp
// Conceptual
LocalFileBackend file;
CompressionHandler handler;
handler.open(path, ReadOptions{.codec = Codec::Auto}, file);

// Default backend when omitted:
handler.open(path, options);  // uses LocalFileBackend (internal or member)
```

Tests may pass a **fake** `StorageBackend` that serves canned compressed bytes without disk I/O.

## Read API

**Chosen: Option C.** Signatures (conceptual):

```cpp
[[nodiscard]] IoResult read(std::span<std::byte> dest);
[[nodiscard]] std::vector<std::byte> read_all();
```

- **`read(dest)`** — returns decompressed bytes copied into `dest` (up to `dest.size()`). At EOF, `bytes == 0` and `error == IoError::Ok`. **`IoError::NotOpen`** if no active session. Backend `IoFailure` maps to `IoError::IoFailure` (no throw). Codec/decompress failures **throw**.
- **`read_all()`** — drains entire decompressed stream; may only be called while open; **throws** if total plaintext would exceed max size cap.

### Usage

```cpp
compression_reader::LocalFileBackend backend;
compression_reader::CompressionHandler h;
h.open("data/logs.json.gz",
       {.codec = compression_reader::Codec::Auto},
       backend);

// Streaming
std::array<std::byte, 4096> stack{};
while (auto r = h.read(std::span(stack)); r.bytes > 0) {
  process(stack.first(r.bytes));
}

// One-shot (tests, small files)
std::vector<std::byte> entire = h.read_all();

h.close();
```

Rejected for Phase 3: pointer-only `read(byte*, size)` without span; separate `eof()` / `read_some` API.

## Context

- **Mission:** [specs/mission.md](../mission.md) — `CompressionHandler` facade, composition, fail loudly.
- **Stack:** [specs/tech-stack.md](../tech-stack.md) — C++17, doctest, premake5.
- **Prior work:**
  - Phase 1 — `specs/2026-06-01_local-uncompressed-io/` (`StorageBackend`, `LocalFileBackend`).
  - Phase 2 — `specs/2026-06-01_codec-layer-memory/` (`ZstdCodec`, `GzipCodec`, decompress sessions).

## Relationship to later phases

- Phase 4 reuses the same type for **write** mode and compress sessions.
- Phase 5 may collapse headers and hide `backend.hpp` / codec headers from typical includes.
- Phase 8 extends injectable backends for remote/range reads without changing codec `feed` semantics.

## Deferred

- Write path and flush-on-close semantics (Phase 4).
- Configurable zstd compression level on handler (Phase 4 / options struct).
- `ReadWrite` backend mode.
- Benchmarks and copy-reduction pass (Phase 7).

# Phase 2 — Codec layer (memory)

**Roadmap:** [Phase 2 — Codec layer (memory)](../roadmap.md#phase-2--codec-layer-memory)  
**Branch:** `phase-2/codec-layer-memory`  
**Date:** 2026-06-01

## Goal

Wrap **zstd** and **gzip (zlib)** for **in-memory** compression and decompression, with a **stream-style session** API (multiple `feed` calls) plus **one-shot** convenience methods. No file I/O and no `CompressionHandler` in this phase.

## In scope

- Per-codec types (e.g. `ZstdCodec`, `GzipCodec`) exposing:
  - **Compress session:** start → zero or more `feed(chunk)` → optional **`consume()`** between feeds → `finish()` → any remaining compressed bytes (`std::vector<std::byte>`).
  - **Decompress session:** start → zero or more `feed(compressed_chunk)` → optional **`consume()`** between feeds → `finish()` → any remaining plaintext bytes.
  - **Incremental output:** **`consume(std::size_t size)`** returns **`std::span<const std::byte>`** over up to `size` bytes starting at the **first unconsumed** output byte (non-owning view into the session buffer). The session tracks **read** and **write** cursors over that buffer; `consume` advances the read cursor without copying.
  - **One-shot helpers:** `compress(all)` / `decompress(all)` implemented as thin wrappers over a single session (full input fed, then `finish()`); helpers need not call `consume`.
- Input chunks: **`std::span<const std::byte>`** (or equivalent).
- Session output: **`consume(size)`** → **`std::span<const std::byte>`**; **`finish()`** → **`std::vector<std::byte>`** containing a **copy** of all bytes still between the read and write cursors after flush (caller-owned).
- **Experimental public headers** under `include/compression_reader/`.
- **premake5:** link **system** `libzstd` and `zlib` by default; **environment variables** override include/lib search paths when set.
- **doctest:** buffer round-trips for both codecs; at least one test feeds input in **multiple chunks** before `finish()`; corrupt-input tests expect **exceptions**.

## Out of scope (this phase)

- `CompressionHandler`, backend integration, or `.zst` / `.gz` file paths (Phases 3–4).
- Exposing raw zstd/zlib file descriptors or threading one session across threads.
- Codec autodetection, compression dictionaries, or advanced zstd frame parameters beyond defaults.
- CI vendoring (Phase 6); env-var overrides only for non-default install locations.

## Decisions (confirmed)

| Topic | Choice |
|-------|--------|
| API shape | **Per-codec types** (`ZstdCodec`, `GzipCodec`) with session + one-shot methods. |
| Session ingest | **`feed(span)`** on both compress and decompress sessions (neutral name; not `Backend::write`). |
| Streaming | **Session API** (`feed` chunks + `finish`) **and** one-shot `compress` / `decompress` wrappers. |
| Error model | **Exceptions** on failure (corrupt data, invalid state, library errors, `finish()` without proper session). |
| Buffer I/O | **Chunks in:** `std::span<const std::byte>`. **Incremental out:** `std::span<const std::byte>` from `consume(size)`. **Final out:** `std::vector<std::byte>` from `finish()` (copy of all remaining unconsumed bytes). |
| Output buffer | Single session buffer with **read cursor** (first unconsumed byte) and **write cursor** (end of unconsumed / ready data). Codec appends at the write end; `consume` advances read; no copy on `consume`. |
| Incremental output | **`consume(size)`** after `feed`; span invalidated by next mutating call on the same session. |
| Dependencies | **System libs by default.** Optional **`ZSTD_ROOT`**, **`ZLIB_ROOT`** (or documented equivalents) for premake include/lib paths. |
| Compression defaults | **zstd:** documented default level (e.g. library default or level 3). **gzip:** `Z_DEFAULT_COMPRESSION` unless tests require otherwise. |
| Session reuse | After `finish()`, session is **ended**; caller starts a new session (new `begin_*` or fresh codec instance—pick one pattern and document). |
| Header visibility | **Experimental** headers; **no** include of `backend.hpp` from codec headers. |

## Design notes

### Session output buffer (`r_remaining` / `w_remaining`)

The session keeps one growable backing array plus a **read offset** into that array:

| Field | Meaning |
|--------|---------|
| **`r_remaining`** | Count of **unconsumed** ready bytes (length of the logical output queue). |
| **`w_remaining`** | Count of bytes **writable** immediately after the unconsumed range (slack in the backing array without realloc). |
| **read offset** | Index of the first unconsumed byte; bytes before it are consumed and may be **reused** after compaction. |

Invariant: `read_offset + r_remaining + w_remaining == buffer.capacity()`.

- **`feed`** / flush **append** at `read_offset + r_remaining`, decreasing `w_remaining`.
- **`consume(size)`** returns a span of length `min(size, r_remaining)` at the read offset, advances the read offset, decreases `r_remaining` (no copy). Freed prefix space is reclaimed on the next **`compact_to_front()`** (before append or `ensure_capacity`).
- **`ensure_capacity(peak)`** — compacts first, then grows the backing array only if `capacity < peak` (so consumed output does not force unbounded growth when the caller drains with `consume`).
- **`finish()`** — flush, then **copy** all `r_remaining` bytes into `std::vector<std::byte>` and reset cursors.

### Session lifecycle (compress)

1. `begin_compress()` — allocates zstd/zlib stream state; resets output buffer and read/write cursors.
2. `feed(span)` — 0..N times; may extend compressed data in `[read, write)`.
3. `consume(size)` (optional, 0..N times) — non-owning view of up to `size` unconsumed bytes; advances **read**. Empty span when `read == write` or `size == 0`.
4. `finish()` — flush, **copy** remaining `[read, write)` to `std::vector<std::byte>`, end session; throws on error.
5. Calling `feed` or `consume` after `finish()` without a new session — **throw** (invalid state).

**Span lifetime:** The span from `consume(size)` is valid only until the next `feed`, `consume`, or `finish` on the **same** session object. Callers that need to retain bytes must copy before the next mutating call.

**Equivalence:** Concatenation of all `consume(...)` spans in order, plus the `finish()` vector, must equal the result of the same session with **no** `consume` calls (only `finish()`), for the same codec and input chunks.

### Session lifecycle (decompress)

Same pattern: `begin_decompress()` → `feed` → optional `consume(size)` → `finish()` (copy of remainder).  
Corrupt or truncated stream must **throw** on `finish()` (or on `feed` if library detects error early—document which).

### `consume(size)` (incremental output)

```cpp
// Conceptual; on both ZstdCodec and GzipCodec, compress and decompress sessions
[[nodiscard]] std::span<const std::byte> consume(std::size_t size);
```

- Callable only while a session is active (after `begin_*`, before `finish()`).
- **`size`:** maximum number of bytes to expose; actual length is **`min(size, write - read)`** (may be **0**).
- **Return:** span starting at the **read** cursor; **read** advances by the returned length.
- **Empty:** no throw when nothing unconsumed or `size == 0`; returns `std::span<const std::byte>{}`.
- **Errors:** library failures still surface from `feed` / `finish`; `consume` does not call the codec beyond cursor bookkeeping.

### `finish()` (owning remainder)

- Flushes the codec into the output buffer (extends **write**).
- Returns **`std::vector<std::byte>`** built by **copying** every byte still in `[read, write)` (insert / assign — owning result for the caller).
- Clears session output state (cursors and active session) after success, same as today’s session end.

### Naming vs Phase 1 backend

- **`Backend::read` / `Backend::write`** — storage I/O to files (Phase 1).
- **`Codec::feed`** — append the next chunk to the **active codec session** (plaintext during compress, compressed bytes during decompress). Same method name in both session modes; meaning follows `begin_compress` vs `begin_decompress`.
- **`Codec::consume`** — take ready **codec output** from the session (compressed bytes in compress mode, plaintext in decompress mode). Not related to reading files from a backend.

### One-shot helpers

```cpp
// Conceptual; names may differ in implementation
std::vector<std::byte> ZstdCodec::compress(std::span<const std::byte> input) const;
std::vector<std::byte> ZstdCodec::decompress(std::span<const std::byte> compressed) const;
```

Implement by running the corresponding session with a single `feed(input)` then `finish()`.

### Chunked test expectation

At least one test per codec splits plaintext into **≥2** `feed` calls before `finish()`, then decompresses (one-shot or chunked `feed`) and compares to original.

### Incremental consume test expectation

At least one test per codec (compress and decompress):

1. Uses **multiple** `feed` calls with at least one **`consume(size)`** between feeds (before `finish()`), with `size` small enough to force multiple consumes across the session.
2. Copies or records all `consume(...)` spans plus the `finish()` vector.
3. Asserts the concatenation is **byte-identical** to the one-shot `compress` / `decompress` result for the same input (or round-trips through the paired operation).

### Relationship to Phase 3

`CompressionHandler` read/write paths will drive these sessions from backend read/write loops without changing codec semantics.

## Context

- **Mission:** [specs/mission.md](../mission.md)
- **Stack:** [specs/tech-stack.md](../tech-stack.md)
- **Prior work:** Phase 1 — `specs/2026-06-01_local-uncompressed-io/`

## Output buffer limits and growth

- **Initial capacity:** `SessionOutputBuffer(max_bytes, initial_bytes)` — default initial **1 MiB** (clamped to max). Used as the floor on the first grow from an empty backing array. **`reserve_capacity(n)`** sets at least `n` bytes exactly (codec stream hints), not doubled.
- **Growth:** after the first allocation, backing size **doubles** until it fits the required size (append / `ensure_capacity` / `grow_to_fit`).
- **Maximum size:** `MAXIMUM_OUTPUT_BUFFER_SIZE` environment variable (decimal byte count), or  
  `SessionOutputBuffer(max_bytes)` when constructed with a non-zero cap. Exceeding the cap throws **`CodecError`**.

## Deferred

- Configurable compression level on `ZstdCodec` / `GzipCodec` constructors (add in Phase 2 if trivial; otherwise Phase 3 options).
- Plumb `SessionOutputBuffer` max cap through `ZstdCodec` / `GzipCodec` constructors (buffer supports it today).

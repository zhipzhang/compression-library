# Phase 4 — `CompressionWriter` write path

**Roadmap:** [Phase 4 — Write path](../roadmap.md#phase-4--write-path)  
**Branch:** `phase-4/compression-writer-write-path`  
**Date:** 2026-06-03

## Goal

Add **`CompressionWriter`** in **write-only** mode: compose **`StorageBackend`** (local file by default) with a **compress session** (`ZstdCodec` / `GzipCodec`), expose a **sequential write API** over plaintext input, and verify that output round-trips through **`CompressionReader`** (Phase 3) with byte-identical plaintext.

External `zstd` / `gunzip` CLI checks remain optional manual spot-checks, not required in CI.

## In scope

- **`CompressionWriter`** (separate type from **`CompressionReader`**):
  - Open a local **`.zst`** or **`.gz`** path for write (path + codec selection per decisions below).
  - **Sequential writes:** `IoResult write(std::span<const std::byte>)` and **`write(const char*, std::size_t)`** overload (mirrors read API).
  - Optional **`write_all(std::span<const std::byte>)`** one-shot helper (loops `write` internally; throws on compress/backend failure).
  - **Buffered flush:** hold compressed output in an internal buffer; **flush to backend when the buffer is full**; on **`close()`**, finish the compress frame and **flush all remaining** compressed bytes, then close the backend.
  - **Close** / RAII: end compress session and backend; no resource leaks.
- **`StorageBackend` injection** with **`LocalFileBackend`** as the default when the caller does not supply a backend.
- Wire caller plaintext → **`feed`** compress session → drain compressed via **`consume`** → internal buffer → **`StorageBackend::write`** when buffer full or on close.
- **Tests:** write via handler → read via **`CompressionReader`** on same path (or in-memory backend where useful); assert plaintext matches. Cover zstd and gzip, chunked writes, empty input, and error cases.
- **Experimental public header** `include/compression_handler/compression_writer.hpp` with stability banner linking to this spec.
- **doctest** coverage; no committed `.zst` / `.gz` binaries in git.

## Out of scope (this phase)

- **Read** API changes beyond what tests need (Phase 3 reader is the verification vehicle).
- **Seek**, tell, or random access.
- **PIMPL** / umbrella header polish (Phase 5).
- **CI matrix** (Phase 6).
- **WriteOptions** zstd level / gzip tuning (library defaults only this phase).
- Handler-level cap on total uncompressed bytes written (`no_cap` — see [Size limits](#size-limits)).
- Public **`flush()`** on the writer (buffer drains automatically; only **`close()`** ends the frame).

## Decisions (confirmed)

| Topic | Choice |
|-------|--------|
| Write type | **`CompressionWriter`** in `compression_writer.hpp` / `compression_writer.cpp` — **not** a write mode on `CompressionReader`. |
| Backend wiring | **`StorageBackend`** via injection; **default** **`LocalFileBackend`** when caller omits backend (same pattern as reader). |
| Open / construction | **`open(path, options, backend?)`** on default-constructed writer; **`close()`** ends session. Backend must outlive writer until `close` when injected. |
| Codec selection | Same rules as read: **`Auto`** from **`.zst`** / **`.gz`** only; missing/ambiguous extension requires explicit **`Zstd`** or **`Gzip`**; explicit enum **wins** over extension; `Auto` alone on unknown extension → **throw** with clear message. |
| Write API | **`IoResult write(std::span<const std::byte>)`** + **`write(const char*, std::size_t)`**; optional **`write_all(...)`** for one-shot tests/small payloads. |
| Plaintext coalescing | **`WriteOptions::plain_feed_size`** (default **64 KiB**). Writes smaller than this append to an internal plaintext buffer and **`feed`** when full. Spans **≥** threshold **`feed`** directly (after flushing any pending plaintext). **`close()`** drains remaining plaintext before **`finish()`**. |
| Flush semantics | **Internal compressed buffer.** When buffered compressed bytes reach **`WriteOptions::compressed_flush_size`** (default **64 KiB**), **`StorageBackend::write`** the full buffer and clear it. **`close()`** calls codec **`finish()`**, writes any tail compressed bytes, then **`backend.close()`**. No public `flush()` in Phase 4. |
| Compress options | **Codec selection only** — default zstd/gzip library levels; no level/strategy fields on `WriteOptions` yet. |
| Verification | **In-library round-trip:** `CompressionWriter` → file (or test backend) → **`CompressionReader`** → compare to known plaintext. Phase 3 + Phase 4 validated together. |
| Size limits | **No handler-level plaintext cap** in Phase 4. Existing **`SessionOutputBuffer`** growth and **`MAXIMUM_OUTPUT_BUFFER_SIZE`** env still apply to codec session buffers. |
| Handler instance rules | **Non-copyable**; movable if implementation allows; one active open session per instance until `close`. |
| Errors | Compress failures **throw** (`CodecError`). Backend **`write`** failures return **`IoResult`** with **`IoError::IoFailure`** on the write path. Backend open/close failures **throw** **`std::system_error`**. |
| Corrupt state | Double `open`, `write` before `open` → documented **`IoError::NotOpen`** or throw (match reader conventions). |

## Design notes

### Composition

```
caller plaintext  -->  feed  -->  ZstdCodec | GzipCodec (compress session)
                              consume  -->  internal compressed buffer
                              -->  backend.write when buffer full
close()  -->  finish() tail  -->  flush remainder  -->  backend.close()
```

- On **open (write):** open backend `FileOpenMode::Write` (create/truncate per `LocalFileBackend` semantics), `begin_compress()` on selected codec.
- **Write loop:** `feed` plaintext chunk; repeatedly `consume` compressed output into internal buffer; when buffer size ≥ flush threshold, `backend.write` entire buffer and clear.
- **Close:** `finish()` compress session; write any buffered compressed bytes; `backend.close()`; idempotent rules documented in header.

### Codec selection

Same table as Phase 3 ([read spec](../2026-06-02_compression-handler-read-path/requirements.md#codec-selection)).

### Backend injection (default local)

```cpp
compression_handler::LocalFileBackend backend;
compression_handler::CompressionWriter writer;
writer.open("out/logs.json.gz",
            {.codec = compression_handler::Codec::Auto},
            backend);
// ...
writer.close();

// Default backend when omitted:
writer.open(path, options);
```

Tests may use a **fake** `StorageBackend` that records writes for assertions without disk I/O, plus temp-file integration tests.

### Flush behavior (example)

Writing **10 MiB** in **100 × 100 KiB** `write()` calls with a **64 KiB** flush threshold:

- Each `write()` feeds the codec; compressed output accumulates in the internal buffer.
- Whenever the buffer holds **≥ 64 KiB** compressed data, that data is written to the backend and the buffer is cleared (multiple times per 100 KiB plaintext write if compression expands output slowly—threshold is on **compressed** byte count).
- **`close()`** emits the codec epilogue (frame end), writes any bytes still in the buffer, then closes the file.

Rejected for Phase 4: public `flush()`; flush-on-every-plaintext-`write()` without buffering; read/write on one type.

## Write API (conceptual)

```cpp
struct WriteOptions {
  Codec codec = Codec::Auto;
  std::size_t plain_feed_size = 64 * 1024;
  std::size_t compressed_flush_size = 64 * 1024;
};

class CompressionWriter {
 public:
  void open(const std::filesystem::path& path, WriteOptions options, StorageBackend& backend);
  void open(const std::filesystem::path& path, WriteOptions options);

  [[nodiscard]] IoResult write(std::span<const std::byte> src);
  [[nodiscard]] IoResult write(const char* src, std::size_t len);

  void write_all(std::span<const std::byte> src);  // throws on failure

  void close();
  [[nodiscard]] bool is_open() const noexcept;
};
```

- **`write`** — feeds plaintext; may trigger backend writes when compressed buffer is full. Returns bytes accepted (typically full `src.size()` unless documented otherwise). **`IoError::NotOpen`** if no session.
- **`write_all`** — convenience; not required for merge if `write` loop suffices in tests, but recommended for symmetry with `read_all()`.

## Context

- **Mission:** [specs/mission.md](../mission.md) — stream-like compress I/O, composition, fail loudly.
- **Stack:** [specs/tech-stack.md](../tech-stack.md) — C++17, doctest, premake5.
- **Prior work:**
  - Phase 1 — `specs/2026-06-01_local-uncompressed-io/`
  - Phase 2 — `specs/2026-06-01_codec-layer-memory/`
  - Phase 3 — `specs/2026-06-02_compression-handler-read-path/`

## Relationship to later phases

- Phase 5 may add umbrella header and hide internals.
- Phase 4 deferred options (zstd level, public `flush`) may land in a small follow-up or Phase 5 docs.
- Phase 7 benchmarks may add write throughput alongside read.
- Phase 8 injectable remote backends reuse the same writer facade.

## Deferred

- `WriteOptions::zstd_compression_level` and gzip tuning.
- Public **`flush()`** without closing the frame.
- `max_uncompressed_size` cap symmetric to read (explicitly **out** for Phase 4).
- CLI-mandatory tests in CI.
- `ReadWrite` single-file session.

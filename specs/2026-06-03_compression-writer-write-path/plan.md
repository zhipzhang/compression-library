# Phase 4 implementation plan

Numbered task groups in dependency order. Complete each group before relying on it in the next.

**Spec folder:** `specs/2026-06-03_compression-writer-write-path/`  
**Branch:** `phase-4/compression-writer-write-path`

Write API: separate **`CompressionWriter`**, `write(span)` + `write(char*, len)`, buffered compressed flush. See [requirements.md](./requirements.md).

---

## 1. API design and experimental header

1. Add **`compression_writer.hpp`** with experimental banner and link to this spec.
2. Define **`WriteOptions`**: `Codec` (reuse or include shared enum), **`compressed_flush_size`** (default 64 KiB).
3. Define **`CompressionWriter`** lifecycle: default-construct + **`open(path, options, StorageBackend&)`** with overload using internal **`LocalFileBackend`**; **`close()`**; destructor closes if still open.
4. Define **`IoResult write(std::span<const std::byte>)`** and **`write(const char*, std::size_t)`**; optional **`write_all(span)`**.
5. Document flush-on-full-buffer, final flush on `close`, EOF/error, and invalid-state rules (write before open, double open, etc.).
6. Do not add write methods to **`CompressionReader`**.

---

## 2. `CompressionWriter` implementation

1. Implement writer with **`StorageBackend&`** + active **`ZstdCodec` or `GzipCodec`** compress session; default **`LocalFileBackend`** when omitted.
2. **`open`:** validate path/mode; resolve codec; `backend.open(Write)`; `begin_compress()`.
3. **Internal compressed buffer** (reused `std::vector<std::byte>` or similar).
4. **`write` loop:** `feed` plaintext → drain via `consume` into buffer → when `buffer.size() >= compressed_flush_size`, `backend.write` entire buffer and clear.
5. **`close`:** `finish()` compress session; `backend.write` any remainder; `backend.close()`; reset state; idempotent.
6. **Errors:** compress failures **throw**; backend write failure → **`IoResult`**; open/close → **`std::system_error`**.

---

## 3. Build integration

1. Add **`compression_writer.cpp`** to library sources (premake glob or explicit entry).
2. Confirm debug build on macOS links zstd/zlib + new sources.
3. Update **`compile_flags.txt`** if needed for new public header.

---

## 4. Tests (doctest)

1. **Round-trip zstd:** known plaintext → `CompressionWriter` (temp path) → `CompressionReader` → `read_all()`; byte-equal.
2. **Round-trip gzip:** same.
3. **Chunked `write`:** small plaintext chunk sizes (e.g. 37 bytes); compare to one-shot `write_all`.
4. **Empty input:** open → close without write (or zero-length write); reader gets empty output.
5. **Buffered flush:** fake or instrumented backend that records write sizes; assert multiple backend writes when plaintext large enough to exceed flush threshold.
6. **Codec `Auto`:** `.zst` / `.gz` paths; explicit codec when extension missing.
7. **Open missing directory / invalid path:** expect `system_error` or documented error.
8. **Not open:** `write` before open → `NotOpen` (or throw — match reader).
9. **Injected backend:** memory or fake backend capturing compressed bytes; optional reader round-trip without disk.
10. **Corrupt session:** if feasible, force compress error (invalid state after close) → throw.

---

## 5. Documentation and roadmap hygiene

1. PR references `specs/2026-06-03_compression-writer-write-path/`.
2. Update [roadmap.md](../roadmap.md) Phase 4 status when [validation.md](./validation.md) passes.
3. Keep [requirements.md](./requirements.md) in sync with implementation.
4. Note any deviation in PR or requirements appendix.

---

## 6. Optional manual spot-check

1. After tests pass, decompress a temp file from a local benchmark or test with `zstd -d` / `gunzip -t` (not required for merge).

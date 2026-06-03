# Phase 3 implementation plan

Numbered task groups in dependency order. Complete each group before relying on it in the next.

**Spec folder:** `specs/2026-06-02_compression-handler-read-path/`  
**Branch:** `phase-3/compression-handler-read-path`

Read API locked: **Option C** — `read(std::span<std::byte>)` + `read_all()`. See [requirements.md](./requirements.md).

---

## 1. API design and experimental header

1. Add **`compression_handler.hpp`** (or agreed name) with experimental banner and link to this spec.
2. Define **read options** type: codec enum (`Zstd`, `Gzip`, `Auto`), any buffer-size override.
3. Define **`CompressionHandler`** lifecycle: default-construct + **`open(path, options, StorageBackend&)`** with overload or default that uses **`LocalFileBackend`**; **`close()`**; destructor closes if still open.
4. Define **`IoResult read(std::span<std::byte>)`** and **`std::vector<std::byte> read_all()`** with max-size policy (`MAXIMUM_OUTPUT_BUFFER_SIZE` / `ReadOptions`).
5. Document EOF, error, and invalid-state rules (read before open, double open, etc.).
6. Keep handler header including only what Phase 3 needs (forward-declare or include backend/codec as appropriate; no write API yet).

---

## 2. Test data (in-test generation)

1. Helper to build **known plaintext** (≥1 KiB pattern + optional empty).
2. Compress via **`ZstdCodec` / `GzipCodec`** in test setup; write to temp path or feed **fake `StorageBackend`**.
3. Optional: also round-trip through **real temp file** + `LocalFileBackend` for integration coverage.
4. No committed `.zst` / `.gz` binaries in git.

---

## 3. `CompressionHandler` read implementation

1. Implement handler with **`StorageBackend&`** (or stored pointer) + active **`ZstdCodec` or `GzipCodec`** decompress session; default **`LocalFileBackend`** when caller omits backend.
2. **`open`:** validate path/mode; select codec; `backend.open(Read)`; `begin_decompress()`.
3. **Internal read loop:** read compressed chunk from backend (default **64 KiB**) → `feed` → drain plaintext via `consume` / buffer; copy into caller `read(dest)` span.
4. **`read_all()`:** loop `read` with growing buffer or internal accumulation; enforce max plaintext cap; throw on exceed.
5. **EOF path:** detect backend exhaustion; `finish()` decompress; `read` returns `bytes == 0`, `Ok`.
6. **`close`:** end session, close backend; idempotent rules documented in header.
7. **Errors:** decompress failures **throw**; backend I/O on read path → `IoResult`; open/close → `std::system_error`.

---

## 4. Build integration

1. Add handler `.cpp` to **`premake5.lua`** library target.
2. Confirm debug build on macOS links existing zstd/zlib + new sources.
3. Update **`compile_flags.txt`** if new public header added.

---

## 5. Tests (doctest)

1. **Generated zstd read:** compress in setup, `read_all()` or chunked `read(span)`; assert plaintext equals expected.
2. **Generated gzip read:** same.
3. **Chunked `read(span)`:** small buffer sizes (e.g. 37 bytes) until EOF; concatenate and compare to expected.
4. **`read_all()`:** matches chunked concatenation for same fixture (zstd + gzip).
5. **Open missing file:** expect exception on open.
6. **Corrupt / truncated stream:** exception on `read` or `close`.
7. **Extension `Auto`:** `.zst` / `.gz` paths; explicit codec when extension missing.
8. **Not open:** `read` / `read_all` before open → `IoError::NotOpen` (or throw — document one rule).
9. **`read_all()` over cap:** throws when plaintext exceeds max (optional test if cap wired).

---

## 6. Documentation and roadmap hygiene

1. PR references `specs/2026-06-02_compression-handler-read-path/`.
2. Update [roadmap.md](../roadmap.md) Phase 3 status when [validation.md](./validation.md) passes.
3. Keep [requirements.md](./requirements.md) in sync with implementation.
4. Note any deviation in PR or requirements appendix.

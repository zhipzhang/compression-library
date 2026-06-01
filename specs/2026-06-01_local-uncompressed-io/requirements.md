# Phase 1 — Local uncompressed I/O

**Roadmap:** [Phase 1 — Local uncompressed I/O](../roadmap.md#phase-1--local-uncompressed-io)  
**Branch:** `phase-1/local-uncompressed-io`  
**Date:** 2026-06-01

## Goal

Introduce a storage **backend abstraction** and a **local file** implementation with no compression. This layer is the foundation for later `CompressionHandler` and codec work.

## In scope

- Define a backend interface: **open, read, write, close**, plus a shared **error representation**.
- Implement **local filesystem** backend using platform file I/O (`std::filesystem` for paths; `fopen`/`fread`/`fwrite` or equivalent for portability).
- **Round-trip tests**: write bytes to a temp file, read them back, assert equality.
- **Experimental public header** for the backend API (clearly marked; not the final `CompressionHandler` surface).

## Out of scope (this phase)

- zstd / gzip / any codec.
- `CompressionHandler` facade.
- Seek, tell, size, or range-read APIs (deferred to Phase 8 / remote design).
- Remote or in-memory backends (tests may use temp files only).
- Windows-specific CI or packaging.

## Decisions (confirmed)

| Topic | Choice |
|-------|--------|
| Error model | **Exceptions** for hard failures (`open`, `close`, invalid state). **Error codes** (or equivalent non-throwing returns) for **read/write** partial failures and recoverable I/O errors. |
| Interface size | **Minimal:** open, read, write, close only — no seek in Phase 1. |
| API visibility | **Public experimental header** (e.g. `include/compression_reader/backend.hpp`) with namespace and docs stating instability until Phase 5 polish. |
| Open modes | **Explicit enum:** `Read`, `Write` only (no `ReadWrite` in Phase 1). `Write` **truncates** an existing file. |
| Exceptions | **`std::system_error`** for `open` / `close` failures (and other hard I/O failures on those paths). |
| Write path creation | On **`Write`**, create **missing parent directories** (`std::filesystem::create_directories`) before opening the file. |
| Phase 1 testing | **Separate read and write** flows only; no combined read/write mode required. |

## Design notes

### Backend contract

- **Open** takes a `std::filesystem::path` (or string convertible) and mode enum; throws **`std::system_error`** on failure (missing file for `Read`, permission denied, etc.). For **`Write`**, ensure parent directories exist before open.
- **Read** / **Write** operate on caller-provided buffers (`std::span<std::byte>` or `void*` + `size_t` — match project C++17 style); return bytes transferred or error code; do not throw for short reads at EOF unless documented.
- **Close** is idempotent-safe or documented as single-use; throws if the platform close fails after a successful open.
- Backend instances are **non-copyable**; movable if implementation allows.

### Local file backend

- One concrete type (e.g. `LocalFileBackend`) implementing the interface.
- Use RAII: destructor closes if still open, or require explicit `close()` — pick one rule and document it in the header.
- Temp files in tests under a dedicated test subdirectory or `std::filesystem::temp_directory_path()`.

### Relationship to later phases

- Codecs (Phase 2) consume **memory buffers** only.
- `CompressionHandler` (Phase 3+) will **compose** this backend with decompressors; keep the interface backend-agnostic (no codec types in backend headers).

## Context

- **Mission:** [specs/mission.md](../mission.md) — composition, fail loudly, local-first storage.
- **Stack:** [specs/tech-stack.md](../tech-stack.md) — C++17, doctest, premake5; backends stay narrow until remote work.
- **Prior work:** Phase 0 skeleton (premake, smoke test, version export) is complete.

## Deferred (not blocking Phase 1)

- `ReadWrite` open mode (add later if needed).
- Default buffer size helpers on the backend (none in Phase 1).

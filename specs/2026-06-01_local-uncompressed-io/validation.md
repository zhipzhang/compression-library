# Phase 1 validation

Criteria for **done** and safe to merge into `main`. Aligns with [roadmap Phase 1](../roadmap.md#phase-1--local-uncompressed-io).

## Build

- [x] From clean tree: `premake5 gmake` (or project-standard generator) succeeds.
- [x] `make -C build config=debug_macosx64` (or documented config) builds library + tests without warnings treated as errors (if enabled).
- [x] Shared and static library targets still link (smoke test from Phase 0 still passes).

## Automated tests

- [x] All doctest targets pass locally: `./bin/Debug/tests` (or documented path).
- [x] **Round-trip:** test writes a known payload to a temp path via local backend, reads it back, bytes match exactly.
- [x] **Failure paths:** at least one test expects an exception on invalid open (e.g. missing file for `Read`).
- [x] **Read/write error path:** at least one test exercises non-throwing error reporting on read or write failure (simulated or platform-appropriate).

## API and scope checks

- [x] Experimental public header exists and documents instability.
- [x] Backend interface exposes only **open, read, write, close** (no seek/size in public API).
- [x] Open modes are **enum**-based (`Read`, `Write`); `Write` truncates existing files and creates missing parent directories (tested).
- [x] Hard failures on open/close use **`std::system_error`** (or subclass) as documented.
- [x] No zstd/zlib linkage or codec code added in this phase.
- [x] No `CompressionHandler` type required for Phase 1 completion.

## Code quality

- [x] No resource leaks in tests (valgrind/ASan optional; RAII review acceptable for v1).
- [x] New sources listed in `premake5.lua`; build artifacts remain gitignored.

## Merge readiness

- [x] Spec trio (`requirements.md`, `plan.md`, `validation.md`) matches implemented behavior.
- [ ] PR description references `specs/2026-06-01_local-uncompressed-io/` and lists validation checklist results.
- [x] Roadmap Phase 1 marked complete only after the above are checked (follow-up commit acceptable).

## Manual spot-check (optional)

- [ ] Small standalone snippet or test binary can open a user path under `/tmp`, write, read — behavior matches tests.

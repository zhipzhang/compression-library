# Phase 1 implementation plan

Numbered task groups in dependency order. Complete each group before relying on it in the next.

---

## 1. Types and experimental API surface

1. Add namespace (e.g. `compression_reader`) and **experimental** banner in public header.
2. Define **open mode enum**: `Read`, `Write` (document truncate + parent-dir creation for `Write`).
3. Define **error code enum** (or strong type) for read/write failures distinct from exceptions.
4. Declare abstract **backend interface** (virtual or concept documented for implementers): `open`, `read`, `write`, `close`.
5. Export symbols from shared/static lib as needed (match existing premake targets).

---

## 2. Local file backend implementation

1. Implement `LocalFileBackend` in `src/` with platform file handle (RAII).
2. **Open:** for `Write`, `create_directories` on `path.parent_path()`; map modes to `fopen` / `open(2)` flags; throw **`std::system_error`** on failure.
3. **Read / write:** loop until buffer filled or EOF / error; return byte count + error code on failure.
4. **Close:** release handle; throw on unrecoverable close error.
5. Ensure move-only semantics and defined behavior on moved-from objects.

---

## 3. Build integration

1. Add new `.cpp` sources to `premake5.lua` for the library target.
2. Confirm **debug** and **release** (or project default configs) compile on macOS.
3. Update `compile_flags.txt` / include paths if new public headers are added.

---

## 4. Tests (doctest)

1. **Write then read round-trip:** known byte pattern, assert full equality.
2. **Read nonexistent file:** expect exception on open.
3. **Write truncate:** write file A, reopen `Write`, write B, read back B only.
4. **EOF read:** read past end returns 0 bytes (or documented behavior) without throw.
5. **Nested write path:** open `Write` on `tmp/a/b/file.dat` when `tmp/a/b/` does not exist; assert file created and writable.

---

## 5. Documentation and roadmap hygiene

1. Short comment block in experimental header: stability warning, link to this spec folder.
2. Update [roadmap.md](../roadmap.md) Phase 1 status when validation passes (separate commit/PR).
3. Note any deviation from decisions in [requirements.md](./requirements.md).

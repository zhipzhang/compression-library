# Benchmarks

## `read_throughput`

Compares reading **100 MiB** decompressed data in **4 KiB** chunks:

- **CLI pipe:** `zstd -d -q --stdout` or `gzip -d -c` into a loop
- **CompressionHandler:** `read(char*, 4 KiB)` on a temp compressed file

```bash
premake5 gmake
make -C build config=release_macosx64 benchmark_read
./bin/Release/benchmark_read
```

Requires `zstd` and `gzip` on `PATH`. Fixtures are written under the system temp directory.

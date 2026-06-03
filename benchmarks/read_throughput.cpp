// Micro-benchmark: 100 MiB decompressed payload, 4 KiB reads.
// Compares CLI pipe (zstd -d / gzip -d) vs CompressionReader.
//
// Build (release): premake5 gmake && make -C build config=release_macosx64 benchmark_read
// Run: ./bin/Release/benchmark_read

#include <compression_handler/compression_reader.hpp>
#include <compression_handler/gzip_codec.hpp>
#include <compression_handler/zstd_codec.hpp>

#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kPlaintextBytes = 100U * 1024U * 1024U;
constexpr std::size_t kReadChunk = 4U * 1024U;

using Clock = std::chrono::steady_clock;

std::vector<std::byte> make_plaintext() {
  std::vector<std::byte> out(kPlaintextBytes);
  std::uint32_t state = 0xC0FFEEU;
  for (std::size_t i = 0; i < out.size(); ++i) {
    state = state * 1664525U + 1013904223U;
    out[i] = static_cast<std::byte>(state & 0xFFU);
  }
  return out;
}

void write_file(const fs::path& path, std::span<const std::byte> data) {
  FILE* f = std::fopen(path.string().c_str(), "wb");
  if (f == nullptr) {
    throw std::runtime_error("fopen failed: " + path.string());
  }
  const std::size_t n =
      std::fwrite(data.data(), 1, data.size(), f);
  std::fclose(f);
  if (n != data.size()) {
    throw std::runtime_error("short write: " + path.string());
  }
}

[[nodiscard]] std::uint64_t sink_add(std::uint64_t sink, const void* data, std::size_t nbytes) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  for (std::size_t i = 0; i < nbytes; ++i) {
    sink = (sink * 1315423911U) ^ static_cast<std::uint64_t>(bytes[i]);
  }
  return sink;
}

struct BenchResult {
  double seconds = 0.0;
  std::uint64_t sink = 0;
  std::size_t bytes = 0;
};

BenchResult bench_pipe_read(const char* cmd) {
  FILE* pipe = popen(cmd, "r");
  if (pipe == nullptr) {
    throw std::runtime_error(std::string{"popen failed: "} + cmd);
  }

  std::vector<char> buf(kReadChunk);
  std::uint64_t sink = 0;
  std::size_t total = 0;

  const auto t0 = Clock::now();
  while (true) {
    const std::size_t n = std::fread(buf.data(), 1, buf.size(), pipe);
    if (n == 0) {
      break;
    }
    sink = sink_add(sink, buf.data(), n);
    total += n;
  }
  const int status = pclose(pipe);
  const auto t1 = Clock::now();

  if (status != 0) {
    throw std::runtime_error(std::string{"decompress command failed: "} + cmd);
  }
  if (total != kPlaintextBytes) {
    throw std::runtime_error("pipe read size mismatch: " + std::to_string(total));
  }

  BenchResult r;
  r.seconds = std::chrono::duration<double>(t1 - t0).count();
  r.sink = sink;
  r.bytes = total;
  return r;
}

BenchResult bench_handler_read(const fs::path& path, compression_handler::Codec codec) {
  compression_handler::CompressionReader handler;
  compression_handler::ReadOptions opts;
  opts.codec = codec;
  opts.max_decompress_size = kPlaintextBytes;

  handler.open(path, opts);

  std::vector<char> buf(kReadChunk);
  std::uint64_t sink = 0;
  std::size_t total = 0;

  const auto t0 = Clock::now();
  for (;;) {
    const auto result = handler.read(buf.data(), buf.size());
    if (result.error == compression_handler::IoError::NotOpen) {
      throw std::runtime_error("handler not open");
    }
    if (result.error != compression_handler::IoError::Ok) {
      throw std::runtime_error("handler read error");
    }
    if (result.bytes == 0) {
      break;
    }
    sink = sink_add(sink, buf.data(), result.bytes);
    total += result.bytes;
  }
  const auto t1 = Clock::now();
  handler.close();

  if (total != kPlaintextBytes) {
    throw std::runtime_error("handler read size mismatch: " + std::to_string(total));
  }

  BenchResult r;
  r.seconds = std::chrono::duration<double>(t1 - t0).count();
  r.sink = sink;
  r.bytes = total;
  return r;
}

void print_row(const char* label, const BenchResult& r) {
  const double mib = static_cast<double>(r.bytes) / (1024.0 * 1024.0);
  const double mib_per_s = mib / r.seconds;
  std::printf("  %-28s %8.3f s  %8.2f MiB/s  sink=0x%016llx\n", label, r.seconds, mib_per_s,
              static_cast<unsigned long long>(r.sink));
}

void run_codec(const char* name, const fs::path& path, const std::string& pipe_cmd,
               compression_handler::Codec codec) {
  std::cout << name << " (" << path.filename().string() << ")\n";
  const BenchResult pipe = bench_pipe_read(pipe_cmd.c_str());
  print_row("CLI pipe (4 KiB reads)", pipe);

  const BenchResult handler = bench_handler_read(path, codec);
  print_row("CompressionReader", handler);

  const double ratio = handler.seconds / pipe.seconds;
  std::printf("  handler / pipe time ratio: %.3f\n\n", ratio);
}

}  // namespace

int main() {
  try {
    const fs::path root = fs::temp_directory_path() / "compression_handler_bench";
    fs::create_directories(root);

    std::cout << "Generating " << (kPlaintextBytes / (1024U * 1024U)) << " MiB plaintext...\n";
    const std::vector<std::byte> plaintext = make_plaintext();

    const fs::path zst_path = root / "bench_100mib.zst";
    const fs::path gz_path = root / "bench_100mib.gz";

    std::cout << "Compressing fixtures...\n";
    write_file(zst_path, compression_handler::ZstdCodec{}.compress(plaintext));
    write_file(gz_path, compression_handler::GzipCodec{}.compress(plaintext));

    std::cout << "\nWarm-up (discarded)...\n";
    (void)bench_pipe_read(("zstd -d -q --stdout " + zst_path.string()).c_str());
    (void)bench_handler_read(zst_path, compression_handler::Codec::Zstd);

    std::cout << "\nBenchmark (100 MiB decompressed, 4 KiB reads):\n\n";
    run_codec("zstd", zst_path, "zstd -d -q --stdout " + zst_path.string(),
              compression_handler::Codec::Zstd);
    run_codec("gzip", gz_path, "gzip -d -c " + gz_path.string(),
              compression_handler::Codec::Gzip);

    std::cout << "Fixtures: " << root << "\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "benchmark_read failed: " << ex.what() << '\n';
    return 1;
  }
}

#include "compression_handler/backend.hpp"

#include <cstdio>
#include <utility>

namespace compression_handler {
namespace {

[[noreturn]] void throw_errno(const char* what) {
  throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace

struct LocalFileBackend::StdioFile {
  FILE* handle = nullptr;
};

LocalFileBackend::~LocalFileBackend() noexcept {
  if (file_ != nullptr) {
    std::fclose(file_->handle);
    delete file_;
    file_ = nullptr;
  }
}

LocalFileBackend::LocalFileBackend(LocalFileBackend&& other) noexcept
    : file_(other.file_), mode_(other.mode_) {
  other.file_ = nullptr;
}

LocalFileBackend& LocalFileBackend::operator=(LocalFileBackend&& other) noexcept {
  if (this != &other) {
    reset();
    file_ = other.file_;
    mode_ = other.mode_;
    other.file_ = nullptr;
  }
  return *this;
}

void LocalFileBackend::reset() noexcept {
  if (file_ != nullptr) {
    std::fclose(file_->handle);
    delete file_;
    file_ = nullptr;
  }
}

void LocalFileBackend::open(const std::filesystem::path& path, FileOpenMode mode) {
  if (file_ != nullptr) {
    throw std::system_error(std::make_error_code(std::errc::device_or_resource_busy),
                            "backend already open");
  }

  if (mode == FileOpenMode::Write) {
    const auto parent = path.parent_path();
    if (!parent.empty()) {
      std::error_code ec;
      std::filesystem::create_directories(parent, ec);
      if (ec) {
        throw std::system_error(ec, "create_directories");
      }
    }
  }

  const char* fmode = (mode == FileOpenMode::Read) ? "rb" : "wb";
  FILE* handle = std::fopen(path.string().c_str(), fmode);
  if (handle == nullptr) {
    throw_errno("fopen");
  }

  file_ = new StdioFile{handle};
  mode_ = mode;
}

IoResult LocalFileBackend::read(std::byte* data, std::size_t size) {
  if (file_ == nullptr) {
    return {0, IoError::NotOpen};
  }
  if (mode_ != FileOpenMode::Read) {
    return {0, IoError::WrongMode};
  }

  std::size_t total = 0;
  while (total < size) {
    const std::size_t chunk =
        std::fread(data + total, 1, size - total, file_->handle);
    if (chunk > 0) {
      total += chunk;
      continue;
    }
    if (std::feof(file_->handle)) {
      break;
    }
    if (std::ferror(file_->handle)) {
      return {total, IoError::IoFailure};
    }
    break;
  }
  return {total, IoError::Ok};
}

IoResult LocalFileBackend::write(const std::byte* data, std::size_t size) {
  if (file_ == nullptr) {
    return {0, IoError::NotOpen};
  }
  if (mode_ != FileOpenMode::Write) {
    return {0, IoError::WrongMode};
  }

  std::size_t total = 0;
  while (total < size) {
    const std::size_t chunk =
        std::fwrite(data + total, 1, size - total, file_->handle);
    if (chunk == 0) {
      if (std::ferror(file_->handle)) {
        return {total, IoError::IoFailure};
      }
      return {total, IoError::IoFailure};
    }
    total += chunk;
  }
  return {total, IoError::Ok};
}

void LocalFileBackend::close() {
  if (file_ == nullptr) {
    return;
  }

  FILE* handle = file_->handle;
  delete file_;
  file_ = nullptr;

  if (std::fclose(handle) != 0) {
    throw_errno("fclose");
  }
}

bool LocalFileBackend::is_open() const noexcept { return file_ != nullptr; }

}  // namespace compression_handler

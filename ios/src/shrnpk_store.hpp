#pragma once

// Shared SHRNPK01 silo pack reader and pl_store backend.
// Supports both read-only packs (AOT tools) and thread-safe writable in-memory
// overlays (iOS app, Widgets VM, macOS runner).

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

extern "C" {
#include "plan/store.h"
}

namespace shrine {

struct ShrnpkEntry {
  const uint8_t* ptr;
  size_t len;
};

struct ShrnpkStoreCtx {
  using CloseHook = void (*)(void*);

  std::mutex mu;
  uint8_t root_hash[32] = {};
  std::unordered_map<std::string, ShrnpkEntry> entries;
  std::unordered_map<std::string, std::vector<uint8_t>> overlay;
  void* owner = nullptr;
  CloseHook close_owner = nullptr;
  const uint8_t* mapped_base = nullptr;
  size_t mapped_len = 0;

  ~ShrnpkStoreCtx() {
    if (close_owner)
      close_owner(owner);
    if (mapped_base && mapped_len)
      ::munmap(const_cast<uint8_t*>(mapped_base), mapped_len);
  }
};

struct ShrnpkOpenOptions {
  bool writable = true;
  void* owner = nullptr;
  ShrnpkStoreCtx::CloseHook close_owner = nullptr;
  std::vector<std::string>* out_hashes = nullptr;
  std::string* out_error = nullptr;
};

namespace detail {

inline bool shrnpk_get(void* ctx, const uint8_t hash[32], uint8_t** out_b,
                       size_t* out_s) {
  auto* p = static_cast<ShrnpkStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  auto oit = p->overlay.find(key);
  if (oit != p->overlay.end()) {
    size_t n = oit->second.size();
    uint8_t* buf = static_cast<uint8_t*>(std::malloc(n ? n : 1));
    if (!buf)
      return false;
    if (n)
      std::memcpy(buf, oit->second.data(), n);
    *out_b = buf;
    *out_s = n;
    return true;
  }
  auto it = p->entries.find(key);
  if (it == p->entries.end())
    return false;
  size_t n = it->second.len;
  uint8_t* buf = static_cast<uint8_t*>(std::malloc(n ? n : 1));
  if (!buf)
    return false;
  if (n)
    std::memcpy(buf, it->second.ptr, n);
  *out_b = buf;
  *out_s = n;
  return true;
}

inline bool shrnpk_has(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<ShrnpkStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  return p->overlay.find(key) != p->overlay.end() ||
         p->entries.find(key) != p->entries.end();
}

inline bool shrnpk_put(void* ctx, const uint8_t hash[32], const uint8_t* bytes,
                       size_t len) {
  auto* p = static_cast<ShrnpkStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::string key(reinterpret_cast<const char*>(hash), 32);
  std::vector<uint8_t> copy;
  if (bytes && len)
    copy.assign(bytes, bytes + len);
  p->overlay[std::move(key)] = std::move(copy);
  return true;
}

inline bool shrnpk_put_root(void* ctx, const uint8_t hash[32]) {
  auto* p = static_cast<ShrnpkStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::memcpy(p->root_hash, hash, 32);
  return true;
}

inline bool shrnpk_get_root(void* ctx, uint8_t hash[32]) {
  auto* p = static_cast<ShrnpkStoreCtx*>(ctx);
  std::lock_guard<std::mutex> lock(p->mu);
  std::memcpy(hash, p->root_hash, 32);
  return true;
}

inline void shrnpk_close(void* ctx) {
  delete static_cast<ShrnpkStoreCtx*>(ctx);
}

inline pl_store* open_shrnpk_impl(const uint8_t* bytes, size_t len,
                                  uint8_t out_root[32],
                                  const ShrnpkOpenOptions& opts,
                                  const uint8_t* mapped_base,
                                  size_t mapped_len) {
  auto set_err = [&](const char* msg) {
    if (opts.out_error)
      *opts.out_error = msg;
  };
  if (!bytes || len < 44 || std::memcmp(bytes, "SHRNPK01", 8) != 0) {
    set_err("invalid SHRNPK01 magic");
    return nullptr;
  }

  auto* ctx = new ShrnpkStoreCtx();
  std::memcpy(ctx->root_hash, bytes + 8, 32);
  if (out_root)
    std::memcpy(out_root, bytes + 8, 32);
  uint32_t count = 0;
  std::memcpy(&count, bytes + 40, 4);
  ctx->entries.reserve(count);
  if (opts.out_hashes)
    opts.out_hashes->reserve(count);

  size_t pos = 44;
  for (uint32_t i = 0; i < count; i++) {
    if (pos + 40 > len) {
      delete ctx;
      set_err("truncated SHRNPK01 header");
      return nullptr;
    }
    std::string key(reinterpret_cast<const char*>(bytes + pos), 32);
    uint64_t slen = 0;
    std::memcpy(&slen, bytes + pos + 32, 8);
    pos += 40;
    if (slen > len - pos) {
      delete ctx;
      set_err("truncated SHRNPK01 entry");
      return nullptr;
    }
    if (opts.out_hashes) {
      ctx->entries.emplace(key,
                           ShrnpkEntry{bytes + pos, static_cast<size_t>(slen)});
      opts.out_hashes->push_back(std::move(key));
    } else {
      ctx->entries.emplace(std::move(key),
                           ShrnpkEntry{bytes + pos, static_cast<size_t>(slen)});
    }
    pos += static_cast<size_t>(slen);
  }

  ctx->owner = opts.owner;
  ctx->close_owner = opts.close_owner;
  ctx->mapped_base = mapped_base;
  ctx->mapped_len = mapped_len;

  pl_store_backend be{};
  be.ctx = ctx;
  be.get = shrnpk_get;
  be.has = shrnpk_has;
  be.get_root = shrnpk_get_root;
  be.close = shrnpk_close;
  if (opts.writable) {
    be.put = shrnpk_put;
    be.put_root = shrnpk_put_root;
  }

  pl_store* store = pl_store_new(be);
  if (!store) {
    ctx->owner = nullptr;
    ctx->close_owner = nullptr;
    ctx->mapped_base = nullptr;
    ctx->mapped_len = 0;
    delete ctx;
    set_err("pl_store_new failed");
    return nullptr;
  }
  store->format = PL_STORE_FORMAT_BUNDLE_V1;
  return store;
}

}  // namespace detail

// Parses an in-memory SHRNPK01 buffer into a pl_store*.
// If `opts.close_owner` is set, ownership of `opts.owner` is taken ONLY on
// success (on failure the caller retains ownership).
inline pl_store* open_shrnpk_buffer(const uint8_t* bytes, size_t len,
                                    uint8_t out_root[32],
                                    const ShrnpkOpenOptions& opts = {}) {
  return detail::open_shrnpk_impl(bytes, len, out_root, opts, nullptr, 0);
}

// Memory-maps a SHRNPK01 bundle file and returns a pl_store* that unmaps it
// automatically when pl_store_free() is called.
inline pl_store* open_shrnpk_file(const char* path, uint8_t out_root[32],
                                  const ShrnpkOpenOptions& opts = {}) {
  auto set_err = [&](const std::string& msg) {
    if (opts.out_error)
      *opts.out_error = msg;
  };
  int fd = ::open(path, O_RDONLY);
  if (fd < 0) {
    set_err(std::string("failed to open bundle: ") + path);
    return nullptr;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || st.st_size < 44) {
    ::close(fd);
    set_err(std::string("invalid bundle size: ") + path);
    return nullptr;
  }
  size_t len = static_cast<size_t>(st.st_size);
  void* mapping = ::mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
  ::close(fd);
  if (mapping == MAP_FAILED) {
    set_err(std::string("mmap failed for bundle: ") + path);
    return nullptr;
  }

  const uint8_t* bytes = static_cast<const uint8_t*>(mapping);
  pl_store* store =
      detail::open_shrnpk_impl(bytes, len, out_root, opts, bytes, len);
  if (!store) {
    ::munmap(mapping, len);
    return nullptr;
  }
  return store;
}

}  // namespace shrine

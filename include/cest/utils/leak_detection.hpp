#ifndef CEST_UTILS_LEAK_DETECTION_HPP
#define CEST_UTILS_LEAK_DETECTION_HPP

/**
 * @file cest/utils/leak_detection.hpp
 * @brief The replaceable global operator new / operator delete of
 * CEST_LEAK_DETECTION. core.hpp includes this file only in the source file
 * that defines CEST_LEAK_DETECTION: there must be one such file per test
 * binary, as for CEST_MAIN.
 *
 * Every block starts with a header that holds the requested size and the
 * leak window (one test) that allocated it, so a test is only charged
 * for its own allocations, whoever frees them. Under AddressSanitizer,
 * ThreadSanitizer and MemorySanitizer, which replace operator new
 * themselves, nothing is replaced and --detect-leaks says so.
 */
#include "cest/core/leak_window.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

#ifdef CEST_UNDER_ALLOCATOR_SANITIZER_

namespace cest::detail {
/// @brief Tells --detect-leaks that a sanitizer owns operator new.
[[maybe_unused]] inline const bool GLeakDetectionUnderSanitizer =
    (GLeakCounters.UnderSanitizer.store(true), true);
} // namespace cest::detail

#else

namespace cest::detail {

/// @brief Stored right before the block given to the program.
struct alignas(std::max_align_t) LeakHeader {
  void *Raw;            ///< What malloc returned, to free it.
  std::size_t Size;     ///< The size the program asked for.
  std::uint64_t Window; ///< The leak window that allocated it; 0 = none.
};

/**
 * @brief Allocates a block with its LeakHeader, and counts it in the open
 * leak window. Calls the new_handler until it succeeds, like operator new.
 * @param size The size asked for.
 * @param alignment The alignment, or 0 for the default.
 * @return The block, or nullptr when it cannot be allocated.
 */
inline void *leakAllocate(std::size_t size, std::size_t alignment) {
  if (alignment < alignof(LeakHeader))
    alignment = alignof(LeakHeader);
  // The block, its header and the alignment slack: a size this close to
  // SIZE_MAX cannot be allocated, as with the default operator new.
  const std::size_t extra = alignment + sizeof(LeakHeader);
  if (size > SIZE_MAX - extra)
    return nullptr;
  for (;;) {
    void *raw = std::malloc(size + extra);
    if (raw != nullptr) {
      const auto start =
          reinterpret_cast<std::uintptr_t>(raw) + sizeof(LeakHeader);
      const auto user =
          (start + alignment - 1) & ~(std::uintptr_t(alignment) - 1);
      auto *header = reinterpret_cast<LeakHeader *>(user) - 1;
      auto &c = GLeakCounters;
      const std::uint64_t window = c.Window.load(std::memory_order_acquire);
      header->Raw = raw;
      header->Size = size;
      header->Window = window;
      if (window != 0) {
        c.Count.fetch_add(1, std::memory_order_relaxed);
        c.Bytes.fetch_add(static_cast<long long>(size),
                          std::memory_order_relaxed);
      }
      return reinterpret_cast<void *>(user);
    }
    std::new_handler handler = std::get_new_handler();
    if (handler == nullptr)
      return nullptr;
    handler();
  }
}

/// @brief Frees a block of leakAllocate(), uncounting it if its window is
/// still open.
/// @param pointer The block, or nullptr.
inline void leakFree(void *pointer) noexcept {
  if (pointer == nullptr)
    return;
  auto *header = static_cast<LeakHeader *>(pointer) - 1;
  auto &c = GLeakCounters;
  if (header->Window != 0 &&
      header->Window == c.Window.load(std::memory_order_acquire)) {
    c.Count.fetch_sub(1, std::memory_order_relaxed);
    c.Bytes.fetch_sub(static_cast<long long>(header->Size),
                      std::memory_order_relaxed);
  }
  std::free(header->Raw);
}

/// @brief leakAllocate() for the nothrow forms: a new_handler may throw
/// std::bad_alloc.
/// @param size The size asked for.
/// @param alignment The alignment, or 0 for the default.
/// @return The block, or nullptr.
inline void *leakAllocateNoThrow(std::size_t size,
                                 std::size_t alignment) noexcept {
  try {
    return leakAllocate(size, alignment);
  } catch (...) {
    return nullptr;
  }
}

/// @brief leakAllocate() for the throwing forms.
/// @param size The size asked for.
/// @param alignment The alignment, or 0 for the default.
/// @return The block.
/// @throws std::bad_alloc When it cannot be allocated.
inline void *leakAllocateOrThrow(std::size_t size, std::size_t alignment) {
  void *p = leakAllocate(size, alignment);
  if (p == nullptr)
    throw std::bad_alloc();
  return p;
}

/// @brief Tells --detect-leaks that the counting operator new is in place.
[[maybe_unused]] inline const bool GLeakDetectionInstalled =
    (GLeakCounters.Installed.store(true), true);

} // namespace cest::detail

// The replaceable forms of <new>: every allocation and deallocation of the
// program goes through them, so --detect-leaks can count them.

/// @cond CEST_ALLOCATION_FUNCTIONS
void *operator new(std::size_t size) {
  return cest::detail::leakAllocateOrThrow(size, 0);
}
void *operator new[](std::size_t size) {
  return cest::detail::leakAllocateOrThrow(size, 0);
}
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
  return cest::detail::leakAllocateNoThrow(size, 0);
}
void *operator new[](std::size_t size, const std::nothrow_t &) noexcept {
  return cest::detail::leakAllocateNoThrow(size, 0);
}
void *operator new(std::size_t size, std::align_val_t alignment) {
  return cest::detail::leakAllocateOrThrow(size,
                                           static_cast<std::size_t>(alignment));
}
void *operator new[](std::size_t size, std::align_val_t alignment) {
  return cest::detail::leakAllocateOrThrow(size,
                                           static_cast<std::size_t>(alignment));
}
void *operator new(std::size_t size, std::align_val_t alignment,
                   const std::nothrow_t &) noexcept {
  return cest::detail::leakAllocateNoThrow(size,
                                           static_cast<std::size_t>(alignment));
}
void *operator new[](std::size_t size, std::align_val_t alignment,
                     const std::nothrow_t &) noexcept {
  return cest::detail::leakAllocateNoThrow(size,
                                           static_cast<std::size_t>(alignment));
}

void operator delete(void *p) noexcept { cest::detail::leakFree(p); }
void operator delete[](void *p) noexcept { cest::detail::leakFree(p); }
void operator delete(void *p, const std::nothrow_t &) noexcept {
  cest::detail::leakFree(p);
}
void operator delete[](void *p, const std::nothrow_t &) noexcept {
  cest::detail::leakFree(p);
}
void operator delete(void *p, std::size_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete[](void *p, std::size_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete(void *p, std::align_val_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete[](void *p, std::align_val_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete(void *p, std::size_t, std::align_val_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept {
  cest::detail::leakFree(p);
}
void operator delete(void *p, std::align_val_t,
                     const std::nothrow_t &) noexcept {
  cest::detail::leakFree(p);
}
void operator delete[](void *p, std::align_val_t,
                       const std::nothrow_t &) noexcept {
  cest::detail::leakFree(p);
}
/// @endcond

#endif // CEST_UNDER_ALLOCATOR_SANITIZER_

#endif // CEST_UTILS_LEAK_DETECTION_HPP

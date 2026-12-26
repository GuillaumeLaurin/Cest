#ifndef CEST_MOCKS_HOT_PATCH_HPP
#define CEST_MOCKS_HOT_PATCH_HPP
// -*-- C++ -*- Header-only

/**
 * @file cest/mocks/hot_patch.hpp
 * @brief cest::hotpatch(): replaces a free function while a guard lives.
 *
 * Philosophy:
 *  * Overwrites the first instructions of a target function with a jump to a
 *    trampoline that calls your replacement. Lets you mock free functions and
 *    non-virtual methods that you can't modify or inject.
 *
 * Supported: Linux and Windows, on x86_64 and aarch64. Not on macOS: the
 * system does not let a program make its own code writable (W^X on the
 * __TEXT segment), so hotpatch() fails there. Use MockFn or
 * cest::VTableGuard instead, which work on every platform.
 *
 * Windows build notes:
 *  * Build tests with /INCREMENTAL:NO. Incremental linking inserts a thunk
 *    (`jmp <real>`) at function entry; taking &fn returns the thunk address,
 *    so the patch hits the wrong bytes.
 *  * Build tests with /guard:cf-. Control Flow Guard rejects indirect jumps
 *    to unregistered targets and triggers FAST_FAIL_GUARD_ICALL_CHECK_FAILURE.
 *  * Apply __declspec(noinline) to target functions in tests, or build with
 *    /Od, to keep the optimizer from inlining or eliding the target.
 */
#include "cest/mocks/patch_list.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#if defined(__linux__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#define CEST_HOTPATCH_POSIX 1
#else
#define CEST_HOTPATCH_POSIX 0
#endif

#if defined(_WIN32)
#include "cest/utils/windows.hpp"
#define CEST_HOTPATCH_WIN32 1
#else
#define CEST_HOTPATCH_WIN32 0
#endif

/// @brief 1 when hot-patching compiles on this platform, else 0. It is 1 on
/// macOS, where patching itself fails at run time.
#define CEST_HOTPATCH_SUPPORTED (CEST_HOTPATCH_POSIX || CEST_HOTPATCH_WIN32)

/// @def CEST_HOTPATCH_POSIX
/// @brief 1 on Linux and macOS (mprotect), else 0. The code compiles on
/// macOS, but patching fails there: see the file's description.
/// @def CEST_HOTPATCH_WIN32
/// @brief 1 on Windows (VirtualProtect), else 0.

namespace cest {

#if CEST_HOTPATCH_SUPPORTED

namespace detail {

// ---------------------------------------------------------------------------
// Architecture-specific code generation (shared across POSIX and Windows)
// ---------------------------------------------------------------------------

#if defined(__x86_64__) || defined(_M_X64)

/// @brief Bytes overwritten at the start of a patched function.
constexpr size_t kPatchSize = 12;

/**
 * @brief Writes an absolute jump to `target` at `dst`:
 * `movabs rax, <target>` (48 B8 + 8 bytes), then `jmp rax` (FF E0).
 * @param dst The start of the patched function; kPatchSize bytes.
 * @param target Where to jump.
 */
inline void writeJump(uint8_t *dst, void *target) {
  dst[0] = 0x48;
  dst[1] = 0xB8;
  uint64_t t = reinterpret_cast<uint64_t>(target);
  std::memcpy(dst + 2, &t, 8);
  dst[10] = 0xFF;
  dst[11] = 0xE0;
}

#elif defined(__aarch64__) || defined(_M_ARM64)

/// @brief Bytes overwritten at the start of a patched function.
constexpr size_t kPatchSize = 16;

/**
 * @brief Writes an absolute jump to `target` at `dst`: `ldr x16, #8`
 * (58000050), `br x16` (D61F0200), then the 8-byte address.
 * @param dst The start of the patched function; kPatchSize bytes.
 * @param target Where to jump.
 */
inline void writeJump(uint8_t *dst, void *target) {
  const uint32_t ldrX16 = 0x58000050;
  const uint32_t brX16 = 0xD61F0200;
  std::memcpy(dst + 0, &ldrX16, 4);
  std::memcpy(dst + 4, &brX16, 4);
  uint64_t t = reinterpret_cast<uint64_t>(target);
  std::memcpy(dst + 8, &t, 8);
}

#else

/// @brief No patch on an unsupported architecture.
constexpr size_t kPatchSize = 0;
/// @brief Unsupported architecture.
/// @throws std::runtime_error Always.
inline void writeJump(uint8_t *, void *) {
  throw std::runtime_error("cest::hotpatch: unsupported architecture");
}

#endif

// ---------------------------------------------------------------------------
// Platform-specific memory protection and instruction-cache flushing
// ---------------------------------------------------------------------------

#if CEST_HOTPATCH_POSIX

/// @brief The size of a memory page.
/// @return sysconf(_SC_PAGESIZE), read once.
inline size_t pageSize() {
  static const size_t p = static_cast<size_t>(::sysconf(_SC_PAGESIZE));
  return p;
}

/**
 * @brief Makes the pages of [addr, addr + len) writable, runs `fn`, then
 * makes them executable again. macOS never allows write and execute at
 * once, so there the pages lose execute while `fn` runs.
 * @param addr The first byte to write.
 * @param len The number of bytes.
 * @param fn Writes the bytes.
 * @throws std::runtime_error When mprotect fails.
 */
template <typename F> inline void withRwx(void *addr, size_t len, F &&fn) {
  const size_t ps = pageSize();
  uintptr_t start = reinterpret_cast<uintptr_t>(addr) & ~(ps - 1);
  uintptr_t end =
      (reinterpret_cast<uintptr_t>(addr) + len + ps - 1) & ~(ps - 1);

#if defined(__APPLE__)
  // macOS enforces W^X strictly: cannot have WRITE + EXEC simultaneously.
  // Toggle: drop EXEC, add WRITE -> modify -> drop WRITE, restore EXEC.
  if (::mprotect(reinterpret_cast<void *>(start), end - start,
                 PROT_READ | PROT_WRITE) != 0) {
    throw std::runtime_error("cest::hotpatch: mprotect RW failed");
  }
  fn();
  ::mprotect(reinterpret_cast<void *>(start), end - start,
             PROT_READ | PROT_EXEC);
#else
  if (::mprotect(reinterpret_cast<void *>(start), end - start,
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
    throw std::runtime_error("cest::hotpatch: mprotect RWX failed");
  }
  fn();
  ::mprotect(reinterpret_cast<void *>(start), end - start,
             PROT_READ | PROT_EXEC);
#endif
}

#if defined(__x86_64__) || defined(_M_X64)
/// @brief Nothing to do: x86-64's instruction cache is coherent with its
/// data cache on the same core.
inline void flushICache(void *, size_t) {
  // x86/x64 instruction cache is coherent with data cache on the same core.
}
#else
/// @brief Flushes the instruction cache for the patched bytes.
/// @param addr The first patched byte.
/// @param len The number of bytes.
inline void flushICache(void *addr, size_t len) {
  __builtin___clear_cache(static_cast<char *>(addr),
                          static_cast<char *>(addr) + len);
}
#endif

#elif CEST_HOTPATCH_WIN32

/**
 * @brief Makes [addr, addr + len) writable and executable, runs `fn`, then
 * restores the protection.
 * @param addr The first byte to write.
 * @param len The number of bytes.
 * @param fn Writes the bytes.
 * @throws std::runtime_error When VirtualProtect fails.
 */
template <typename F> inline void withRwx(void *addr, size_t len, F &&fn) {
  DWORD oldProtect = 0;
  if (!::VirtualProtect(addr, len, PAGE_EXECUTE_READWRITE, &oldProtect)) {
    throw std::runtime_error("cest::hotpatch: VirtualProtect RWX failed");
  }
  fn();
  DWORD tmp = 0;
  // Best-effort restore; if this fails we've at least written the patch.
  ::VirtualProtect(addr, len, oldProtect, &tmp);
}

/// @brief Flushes the instruction cache for the patched bytes.
/// @param addr The first patched byte.
/// @param len The number of bytes.
inline void flushICache(void *addr, size_t len) {
  // Required on Windows even on x64: other threads may have prefetched the
  // old bytes, and Microsoft's contract requires the explicit flush.
  ::FlushInstructionCache(::GetCurrentProcess(), addr, len);
}

#endif

} // namespace detail

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

/**
 * @brief Restores a patched function when destroyed (RAII). Returned by
 * hotpatch() and hotpatchMethod(); keep it alive while the patch must hold.
 * The guards of one function can be destroyed in any order: the most recent
 * one left is active.
 */
class [[nodiscard("store the guard: the patch ends with it")]] HotpatchGuard {
public:
  /// @brief A guard that restores nothing.
  HotpatchGuard() = default;

  /// @brief Takes over a patch that was just installed.
  /// @param target The patched function.
  /// @param saved The bytes the patch replaced.
  HotpatchGuard(void *target, std::vector<uint8_t> saved)
      : Patch(Patches::add(target, std::move(saved))) {}

  /// @brief Moves the patch into this guard.
  /// @param o The guard to take it from.
  HotpatchGuard(HotpatchGuard &&o) noexcept = default;

  /// @brief Removes this guard's patch, then takes over `o`'s.
  /// @param o The guard to take it from.
  /// @return This guard.
  HotpatchGuard &operator=(HotpatchGuard &&o) noexcept {
    if (this != &o) {
      restore();
      Patch = std::move(o.Patch);
    }
    return *this;
  }

  HotpatchGuard(const HotpatchGuard &) = delete;
  HotpatchGuard &operator=(const HotpatchGuard &) = delete;

  /// @brief Removes the patch.
  ~HotpatchGuard() { restore(); }

  /// @brief Removes the patch now; later calls do nothing.
  void restore() {
    if (!Patch)
      return;

    void *target = Patch->Target;
    Patches::remove(std::move(Patch), [&](const std::vector<uint8_t> &saved) {
      detail::withRwx(target, saved.size(),
                      [&] { std::memcpy(target, saved.data(), saved.size()); });
      detail::flushICache(target, saved.size());
    });
  }

private:
  using Patches = detail::PatchList<std::vector<uint8_t>>;
  std::unique_ptr<Patches::Patch> Patch;
};

namespace detail {
/**
 * @brief Overwrites the first bytes of `target` with a jump to
 * `replacement`. hotpatch() and hotpatchMethod() both go through it.
 * @param target The code to patch.
 * @param replacement Where the jump goes.
 * @return A guard that restores the original bytes when destroyed.
 * @throws std::runtime_error When the code cannot be made writable.
 */
inline HotpatchGuard patchAt(void *target, void *replacement) {
  if constexpr (kPatchSize == 0) {
    // No jump encoding for this architecture: say so before touching any
    // page protection, whose failure on an empty range would hide it.
    writeJump(static_cast<uint8_t *>(target), replacement);
  }
  std::vector<uint8_t> saved(kPatchSize);

  withRwx(target, kPatchSize, [&] {
    std::memcpy(saved.data(), target, kPatchSize);
    writeJump(static_cast<uint8_t *>(target), replacement);
  });

  flushICache(target, kPatchSize);
  return HotpatchGuard(target, std::move(saved));
}
} // namespace detail

/**
 * @brief Replaces a free function: every call to `target` runs
 * `replacement` until the guard is destroyed.
 *
 * Build with Cest::Mock (or mark `target` with CEST_MOCKABLE under
 * Cest::MockStrict) so the calls are not inlined.
 *
 * @code
 * int fetchPrice();
 * int fakePrice() { return 42; }
 * auto guard = cest::hotpatch(&fetchPrice, &fakePrice);
 * @endcode
 *
 * @param target The function to replace.
 * @param replacement The function to run instead, with the same signature.
 * @return A guard that restores `target` when destroyed.
 */
template <typename Fn> HotpatchGuard hotpatch(Fn *target, Fn *replacement) {
  return detail::patchAt(reinterpret_cast<void *>(target),
                         reinterpret_cast<void *>(replacement));
}

#else // !CEST_HOTPATCH_SUPPORTED

/// @brief Hot-patching is not available on this platform. Move-only, with
/// a destructor, like the real guard: `auto guard = hotpatch(...)` is not an
/// unused variable here either.
class [[nodiscard("store the guard: the patch ends with it")]] HotpatchGuard {
public:
  HotpatchGuard() = default;
  HotpatchGuard(HotpatchGuard &&) noexcept = default;
  HotpatchGuard &operator=(HotpatchGuard &&) noexcept = default;
  HotpatchGuard(const HotpatchGuard &) = delete;
  HotpatchGuard &operator=(const HotpatchGuard &) = delete;
  /// @brief Does nothing.
  ~HotpatchGuard() {}

  /// @brief Does nothing.
  void restore() {}
};

namespace detail {
/// @brief Hot-patching is not available on this platform.
/// @return Never returns.
/// @throws std::runtime_error Always.
[[noreturn]] inline HotpatchGuard patchAt(void *, void *) {
  throw std::runtime_error(
      "cest::hotpatch: runtime patching not compiled in for this platform. "
      "Use MockFn<> via dependency injection instead.");
}
} // namespace detail

/// @brief Hot-patching is not available on this platform.
/// @return Never returns.
/// @throws std::runtime_error Always.
template <typename Fn> HotpatchGuard hotpatch(Fn *target, Fn *replacement) {
  return detail::patchAt(reinterpret_cast<void *>(target),
                         reinterpret_cast<void *>(replacement));
}

#endif // CEST_HOTPATCH_SUPPORTED

} // namespace cest

#endif // CEST_MOCKS_HOT_PATCH_HPP
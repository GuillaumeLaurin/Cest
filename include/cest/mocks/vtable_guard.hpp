#ifndef CEST_MOCKS_VTABLE_GUARD_HPP
#define CEST_MOCKS_VTABLE_GUARD_HPP
// -*- C++ -*- Header-only

/**
 * @file include/cest/mocks/vtable_guard.hpp
 * Replace one virtual method, for one instance or for a whole class, by
 * editing virtual tables instead of code.
 *
 * @code
 * struct Service { virtual ~Service() = default; virtual int fetch(int); };
 * int fakeFetch(Service *, int) { return 42; }
 *
 * Service service;
 * auto guard = cest::VTableGuard::forInstance(&service, &Service::fetch,
 *                                             &fakeFetch);
 * // Calls through a Service pointer or reference on `service` now reach
 * // fakeFetch. Other instances are not affected. The vptr is restored when
 * // `guard` is destroyed.
 * @endcode
 *
 * - forInstance copies the instance's virtual table to the heap, replaces
 *   one slot in the copy, and points the instance's vptr at the copy. No
 *   code and no shared table is modified.
 * - forClass replaces the slot in the class's own virtual table, so every
 *   instance is affected. The table's page is made writable for the change
 *   (and, on Linux and macOS, stays writable).
 * - The slot of `&Class::method` is found automatically on the Itanium ABI
 *   (GCC and Clang on Linux and macOS). With the MSVC ABI (MSVC, clang-cl,
 *   Clang targeting *-windows-msvc), a pointer to a virtual member is a
 *   thunk that holds no index: use forInstanceSlot / forClassSlot with the
 *   slot index instead.
 *
 * Caveats:
 * - The guard must not outlive the instance.
 * - One vptr at the start of the object is assumed. With multiple
 *   inheritance, pass a pointer to the base sub-object that declares the
 *   method.
 * - The replacement is a free function taking the instance pointer first.
 *   That matches the member calling convention on the 64-bit ABIs Cest
 *   supports, except for methods that return a class by value through a
 *   hidden pointer on MSVC: replace those with a method of a derived class
 *   (see the README).
 * - The compiler may call a virtual method directly when it can prove the
 *   target (devirtualization): when it knows the dynamic type, or when the
 *   class is `final` or has internal linkage (an anonymous namespace), or
 *   with LTO / -fwhole-program. Such calls skip the table.
 * - typeid and dynamic_cast keep working: the copied table keeps the RTTI
 *   pointer and the offset-to-top.
 */

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#include "cest/utils/windows.hpp"
#define CEST_VTABLE_WIN32 1
#else
#include <sys/mman.h>
#include <unistd.h>
#define CEST_VTABLE_WIN32 0
#endif

#if defined(_MSC_VER)
#define CEST_VTABLE_MSVC_ABI 1
#else
#define CEST_VTABLE_MSVC_ABI 0
#endif

// The copy of a table reads past its end (its length is unknown), which
// AddressSanitizer would report: the copy is not instrumented.
#if defined(__clang__) || defined(__GNUC__)
#define CEST_VTABLE_NO_ASAN __attribute__((no_sanitize_address))
#else
#define CEST_VTABLE_NO_ASAN
#endif

namespace cest {

namespace detail {

/// Entries before the address the vptr holds: offset-to-top and RTTI on
/// Itanium, the complete object locator on MSVC.
inline constexpr std::size_t VTablePrefix = CEST_VTABLE_MSVC_ABI ? 1 : 2;

/// Most entries a copied table holds, prefix excluded.
inline constexpr std::size_t VTableMaxEntries = 512;

inline std::size_t vtablePageSize() {
#if CEST_VTABLE_WIN32
  SYSTEM_INFO info;
  ::GetSystemInfo(&info);
  return static_cast<std::size_t>(info.dwPageSize);
#else
  return static_cast<std::size_t>(::sysconf(_SC_PAGESIZE));
#endif
}

/// Whether the page holding `address` can be read.
inline bool pageReadable(const void *address) {
#if CEST_VTABLE_WIN32
  MEMORY_BASIC_INFORMATION info;
  if (::VirtualQuery(address, &info, sizeof(info)) == 0)
    return false;
  const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                         PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                         PAGE_EXECUTE_WRITECOPY;
  return info.State == MEM_COMMIT && (info.Protect & readable) != 0 &&
         (info.Protect & PAGE_GUARD) == 0;
#else
  const std::size_t page = vtablePageSize();
  const auto start = reinterpret_cast<std::uintptr_t>(address) & ~(page - 1);
  // msync fails with ENOMEM on an unmapped page; a mapped page of a
  // virtual table is readable.
  return ::msync(reinterpret_cast<void *>(start), page, MS_ASYNC) == 0;
#endif
}

/// How many entries of a table can be copied from `first` on: up to
/// VTableMaxEntries, without reading an unmapped page. The table's real
/// length is not known, so the copy may hold entries of whatever follows
/// it; they are never called.
inline std::size_t readableEntries(void *const *first) {
  const std::size_t page = vtablePageSize();
  const auto begin = reinterpret_cast<std::uintptr_t>(first);
  std::uintptr_t end = (begin & ~(page - 1)) + page;
  const std::uintptr_t limit = begin + VTableMaxEntries * sizeof(void *);
  while (end < limit && pageReadable(reinterpret_cast<const void *>(end)))
    end += page;
  if (end > limit)
    end = limit;
  return static_cast<std::size_t>(end - begin) / sizeof(void *);
}

/// Copy `count` table entries. Volatile reads, so that the loop is not turned
/// into a (sanitized) memcpy call.
CEST_VTABLE_NO_ASAN inline void
copyEntries(void **destination, void *const *source, std::size_t count) {
  const auto *from = static_cast<void *const volatile *>(source);
  for (std::size_t i = 0; i < count; ++i)
    destination[i] = from[i];
}

/// Run `change` with the page(s) of `address` writable. On Windows the
/// previous protection is restored afterwards. POSIX has no portable way to
/// read it back, and the page may also hold writable data, so it is left
/// readable and writable.
template <typename F> void withWritableTable(void *address, F &&change) {
  const std::size_t page = vtablePageSize();
  const auto start = reinterpret_cast<std::uintptr_t>(address) & ~(page - 1);
  const std::size_t length = (reinterpret_cast<std::uintptr_t>(address) +
                              sizeof(void *) - start + page - 1) &
                             ~(page - 1);
#if CEST_VTABLE_WIN32
  DWORD previous = 0;
  if (!::VirtualProtect(reinterpret_cast<void *>(start), length, PAGE_READWRITE,
                        &previous))
    throw std::runtime_error("cest::VTableGuard: VirtualProtect failed");
  change();
  DWORD ignored = 0;
  ::VirtualProtect(reinterpret_cast<void *>(start), length, previous, &ignored);
#else
  if (::mprotect(reinterpret_cast<void *>(start), length,
                 PROT_READ | PROT_WRITE) != 0)
    throw std::runtime_error("cest::VTableGuard: mprotect failed: the "
                             "virtual table cannot be made writable");
  change();
#endif
}

/// The slot of a virtual method, from its member pointer (Itanium ABI).
/// Throws for a non-virtual method.
template <typename MemFn> std::size_t virtualSlot(MemFn method) {
  static_assert(sizeof(MemFn) == 2 * sizeof(void *),
                "unexpected member function pointer layout");
  std::uintptr_t ptr = 0;
  std::ptrdiff_t adj = 0;
  std::memcpy(&ptr, &method, sizeof(ptr));
  std::memcpy(&adj, reinterpret_cast<const char *>(&method) + sizeof(ptr),
              sizeof(adj));
#if defined(__arm__) || defined(__aarch64__)
  // ARM variant: the low bit of the adjustment flags a virtual method, and
  // the pointer is the offset in the table.
  const bool isVirtual = (adj & 1) != 0;
  const std::uintptr_t offset = ptr;
#else
  // Generic Itanium: a virtual method is 1 + its offset in the table.
  const bool isVirtual = (ptr & 1) != 0;
  const std::uintptr_t offset = ptr - 1;
#endif
  if (!isVirtual)
    throw std::invalid_argument(
        "cest::VTableGuard: the method is not virtual; use hotpatchMethod");
  return static_cast<std::size_t>(offset / sizeof(void *));
}

/// The replacement as a table entry.
template <typename Fn> void *entryOf(Fn function) {
  static_assert(sizeof(Fn) == sizeof(void *),
                "the replacement must be a plain function pointer");
  void *entry = nullptr;
  std::memcpy(&entry, &function, sizeof(entry));
  return entry;
}

} // namespace detail

/// Restores what it replaced when destroyed. Move-only. See the file
/// comment and the README section "Tier B2: VTableGuard".
class VTableGuard {
public:
  /// Point `instance`'s vptr at a copy of its table in which the slot of
  /// `method` calls `replacement`. Only this instance is affected.
  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forInstance(Class *instance, Ret (Base::*method)(Args...),
              Ret (*replacement)(Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forInstanceSlot(static_cast<Base *>(instance), slotOf(method),
                           replacement);
  }

  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forInstance(Class *instance, Ret (Base::*method)(Args...) const,
              Ret (*replacement)(const Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forInstanceSlot(static_cast<const Base *>(instance), slotOf(method),
                           replacement);
  }

  /// Replace slot `slot` (0 = first virtual function) of `instance`'s own
  /// copy of its table. Works on every ABI; on MSVC count the virtual
  /// functions in declaration order, a virtual destructor taking one slot
  /// (two on Itanium).
  template <typename Class, typename Fn>
  [[nodiscard]] static VTableGuard
  forInstanceSlot(Class *instance, std::size_t slot, Fn replacement) {
    static_assert(std::is_polymorphic_v<std::remove_cv_t<Class>>,
                  "VTableGuard needs a class with virtual methods");
    VTableGuard guard;
    void *object = const_cast<std::remove_cv_t<Class> *>(instance);
    void **original = nullptr;
    std::memcpy(&original, object, sizeof(original));

    const std::size_t entries =
        detail::readableEntries(original - detail::VTablePrefix) -
        detail::VTablePrefix;
    if (slot >= entries)
      throw std::out_of_range("cest::VTableGuard: slot out of range");

    guard.Copy = std::make_unique<void *[]>(detail::VTablePrefix + entries);
    detail::copyEntries(guard.Copy.get(), original - detail::VTablePrefix,
                        detail::VTablePrefix + entries);
    void **copied = guard.Copy.get() + detail::VTablePrefix;
    copied[slot] = detail::entryOf(replacement);

    std::memcpy(object, &copied, sizeof(copied));
    guard.Object = object;
    guard.Original = original;
    guard.Installed = copied;
    return guard;
  }

  /// Replace the slot of `method` in the class's own table: every instance
  /// whose dynamic type uses that table is affected, until the guard is
  /// destroyed.
  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forClass(Class *anyInstance, Ret (Base::*method)(Args...),
           Ret (*replacement)(Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forClassSlot(static_cast<Base *>(anyInstance), slotOf(method),
                        replacement);
  }

  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forClass(Class *anyInstance, Ret (Base::*method)(Args...) const,
           Ret (*replacement)(const Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forClassSlot(static_cast<const Base *>(anyInstance), slotOf(method),
                        replacement);
  }

  /// forClass with an explicit slot (see forInstanceSlot).
  template <typename Class, typename Fn>
  [[nodiscard]] static VTableGuard
  forClassSlot(Class *anyInstance, std::size_t slot, Fn replacement) {
    static_assert(std::is_polymorphic_v<std::remove_cv_t<Class>>,
                  "VTableGuard needs a class with virtual methods");
    VTableGuard guard;
    const void *object = anyInstance;
    void **table = nullptr;
    std::memcpy(&table, object, sizeof(table));
    void **entry = table + slot;
    guard.Slot = entry;
    guard.SavedEntry = *entry;
    void *const replacementEntry = detail::entryOf(replacement);
    detail::withWritableTable(entry, [&] { *entry = replacementEntry; });
    return guard;
  }

  VTableGuard(VTableGuard &&other) noexcept { *this = std::move(other); }

  VTableGuard &operator=(VTableGuard &&other) noexcept {
    if (this != &other) {
      restore();
      Copy = std::move(other.Copy);
      Object = std::exchange(other.Object, nullptr);
      Original = std::exchange(other.Original, nullptr);
      Installed = std::exchange(other.Installed, nullptr);
      Slot = std::exchange(other.Slot, nullptr);
      SavedEntry = std::exchange(other.SavedEntry, nullptr);
    }
    return *this;
  }

  VTableGuard(const VTableGuard &) = delete;
  VTableGuard &operator=(const VTableGuard &) = delete;

  ~VTableGuard() { restore(); }

  /// Put back what was replaced now, instead of at destruction.
  void restore() noexcept {
    if (Object != nullptr) {
      void **current = nullptr;
      std::memcpy(&current, Object, sizeof(current));
      // Leave a vptr alone that something else changed since.
      if (current == Installed)
        std::memcpy(Object, &Original, sizeof(Original));
      Object = nullptr;
    }
    if (Slot != nullptr) {
      void **entry = Slot;
      void *saved = SavedEntry;
      try {
        detail::withWritableTable(entry, [&] { *entry = saved; });
      } catch (...) {
      }
      Slot = nullptr;
    }
    Copy.reset();
  }

private:
  VTableGuard() = default;

  template <typename MemFn> static std::size_t slotOf(MemFn method) {
#if CEST_VTABLE_MSVC_ABI
    static_assert(sizeof(MemFn) == 0,
                  "with the MSVC ABI a pointer to a virtual method holds no "
                  "slot index: use forInstanceSlot / forClassSlot");
    (void)method;
    return 0;
#else
    return detail::virtualSlot(method);
#endif
  }

  // forInstance: the instance, its table, and the copy installed in it.
  std::unique_ptr<void *[]> Copy;
  void *Object = nullptr;
  void **Original = nullptr;
  void **Installed = nullptr;
  // forClass: the entry replaced and its previous value.
  void **Slot = nullptr;
  void *SavedEntry = nullptr;
};

} // namespace cest

#endif // CEST_MOCKS_VTABLE_GUARD_HPP

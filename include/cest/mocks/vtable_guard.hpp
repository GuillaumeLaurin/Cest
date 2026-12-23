#ifndef CEST_MOCKS_VTABLE_GUARD_HPP
#define CEST_MOCKS_VTABLE_GUARD_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/mocks/vtable_guard.hpp
 * @brief Replaces one virtual method, for one instance or for a whole class, by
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
 *   Prefer passing it as a template argument (forInstance<&fake>(...)):
 *   VTableGuard then puts a member function in the table that calls it, so
 *   the call follows the member calling convention on every ABI. Passed as
 *   an argument, the function itself goes in the table. That works on the
 *   64-bit ABIs, except for methods that return a class by value on MSVC,
 *   and does not compile on 32-bit Windows (__thiscall).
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

#if defined(_WIN32) && (defined(_M_IX86) || defined(__i386__))
#define CEST_VTABLE_THISCALL 1
#else
#define CEST_VTABLE_THISCALL 0
#endif

/// @def CEST_VTABLE_WIN32
/// @brief 1 on Windows (VirtualProtect), 0 elsewhere (mprotect).
/// @def CEST_VTABLE_MSVC_ABI
/// @brief 1 with the MSVC ABI, where the slot of a method must be given.
/// @def CEST_VTABLE_THISCALL
/// @brief 1 on 32-bit Windows, where methods are called with `__thiscall`
/// (`this` in a register): a free function cannot go in a table there, and
/// the replacement must be passed as a template argument.

// The copy of a table reads past its end (its length is unknown), which
// AddressSanitizer would report: the copy is not instrumented.
#if defined(__clang__) || defined(__GNUC__)
#define CEST_VTABLE_NO_ASAN __attribute__((no_sanitize_address))
#else
#define CEST_VTABLE_NO_ASAN
#endif

/// @def CEST_VTABLE_NO_ASAN
/// @brief Leaves a function out of AddressSanitizer's checks.

namespace cest {

namespace detail {

/// @brief Entries before the address the vptr holds: offset-to-top and RTTI on
/// Itanium, the complete object locator on MSVC.
inline constexpr std::size_t VTablePrefix = CEST_VTABLE_MSVC_ABI ? 1 : 2;

/// @brief Most entries a copied table holds, prefix excluded.
inline constexpr std::size_t VTableMaxEntries = 512;

/// @brief The size of a memory page.
/// @return The page size of the system.
inline std::size_t vtablePageSize() {
#if CEST_VTABLE_WIN32
  SYSTEM_INFO info;
  ::GetSystemInfo(&info);
  return static_cast<std::size_t>(info.dwPageSize);
#else
  return static_cast<std::size_t>(::sysconf(_SC_PAGESIZE));
#endif
}

/// @brief Whether the page holding `address` can be read.
/// @param address Any address.
/// @return True for a mapped, readable page.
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
/// @param first The table's first entry.
/// @return The number of entries that can be copied.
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

/// @brief Copies `count` table entries. Volatile reads, so that the loop is
/// not turned into a (sanitized) memcpy call.
/// @param destination The copy.
/// @param source The table.
/// @param count The number of entries.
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
/// @param address An entry of the table.
/// @param change Writes the entry.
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

/// @brief The slot of a virtual method, from its member pointer (Itanium
/// ABI).
/// @param method A pointer to a virtual member function.
/// @return Its index in the virtual table.
/// @throws std::invalid_argument For a non-virtual method.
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

/// @brief The replacement as a table entry. Does not compile on 32-bit
/// Windows, where a free function does not follow the member calling
/// convention: use the template forms there.
/// @param function A plain function pointer.
/// @return Its address.
template <typename Fn> void *entryOf(Fn function) {
  static_assert(sizeof(Fn) == sizeof(void *),
                "the replacement must be a plain function pointer");
  static_assert(!CEST_VTABLE_THISCALL || sizeof(Fn) == 0,
                "on 32-bit Windows methods are called with __thiscall, which "
                "a free function does not follow: pass the replacement as a "
                "template argument, as in "
                "VTableGuard::forInstance<&replacement>(instance, method)");
  void *entry = nullptr;
  std::memcpy(&entry, &function, sizeof(entry));
  return entry;
}

/// @brief False for any replacement: delays a static_assert until the
/// template is used.
template <auto> inline constexpr bool AlwaysFalse = false;

/**
 * @brief A member function that calls `Replacement`, to put in a virtual
 * table. Being a member function, it follows the member calling convention
 * (`__thiscall` on 32-bit Windows, the hidden return pointer after `this`
 * on MSVC), whatever the replacement's.
 * @tparam Replacement A free function taking the instance pointer first.
 */
template <auto Replacement> struct MemberThunk {
  static_assert(AlwaysFalse<Replacement>,
                "the replacement must be a plain function taking the "
                "instance pointer first");
};

/// @cond CEST_SPECIALIZATIONS
template <typename Self, typename Ret, typename... Args,
          Ret (*Replacement)(Self *, Args...)>
struct MemberThunk<Replacement> {
  using Instance = Self;
  Ret call(Args... args) {
    return Replacement(reinterpret_cast<Self *>(this),
                       static_cast<Args &&>(args)...);
  }
};
/// @endcond

/// @brief The address of the code of `MemberThunk<Replacement>::call`.
/// @tparam Replacement A free function taking the instance pointer first.
/// @return A table entry that calls `Replacement`.
template <auto Replacement> void *thunkEntry() {
  auto method = &MemberThunk<Replacement>::call;
  // A pointer to a non-virtual member of a class without bases holds the
  // code address first (alone with MSVC, followed by an adjustment of 0 on
  // Itanium).
  static_assert(sizeof(method) >= sizeof(void *));
  void *entry = nullptr;
  std::memcpy(&entry, &method, sizeof(entry));
  return entry;
}

/// @brief The type `Replacement` takes as its instance, `const` included.
template <auto Replacement>
using ThunkInstance = typename MemberThunk<Replacement>::Instance;

} // namespace detail

/// @brief Restores what it replaced when destroyed. Move-only. See the file
/// comment and the README section "Tier B2: VTableGuard".
class VTableGuard {
public:
  /**
   * @brief Points `instance`'s vptr at a copy of its table in which the slot
   * of `method` calls `replacement`. Only this instance is affected.
   * @param instance The object to change.
   * @param method The virtual method to replace.
   * @param replacement A free function taking the object pointer first.
   * @return The guard; the change lasts while it lives.
   */
  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forInstance(Class *instance, Ret (Base::*method)(Args...),
              Ret (*replacement)(Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forInstanceSlot(static_cast<Base *>(instance), slotOf(method),
                           replacement);
  }

  /**
   * @brief forInstance() for a const virtual method.
   * @param instance The object to change.
   * @param method The const virtual method to replace.
   * @param replacement A free function taking the object pointer first.
   * @return The guard; the change lasts while it lives.
   */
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
  /// @param instance The object to change.
  /// @param slot The index of the virtual function.
  /// @param replacement A free function taking the object pointer first.
  /// @return The guard; the change lasts while it lives.
  /// Does not compile on 32-bit Windows: use the template form there.
  template <typename Class, typename Fn>
  [[nodiscard]] static VTableGuard
  forInstanceSlot(Class *instance, std::size_t slot, Fn replacement) {
    return installInInstance(instance, slot, detail::entryOf(replacement));
  }

  /**
   * @brief forInstance() with the replacement as a template argument. The
   * table gets a member function that calls it, so it works on every ABI,
   * 32-bit Windows included, and for methods returning a class by value.
   * @code
   * auto guard = cest::VTableGuard::forInstance<&fakeFetch>(&service,
   *                                                       &Service::fetch);
   * @endcode
   * @tparam Replacement A free function taking the object pointer first.
   * @param instance The object to change.
   * @param method The virtual method to replace.
   * @return The guard; the change lasts while it lives.
   */
  template <auto Replacement, typename Class, typename Base, typename Ret,
            typename... Args>
  [[nodiscard]] static VTableGuard forInstance(Class *instance,
                                               Ret (Base::*method)(Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    static_assert(
        std::is_same_v<decltype(Replacement), Ret (*)(Base *, Args...)>,
        "the replacement must be Ret (*)(Base *, Args...)");
    return forInstanceSlot<Replacement>(static_cast<Base *>(instance),
                                        slotOf(method));
  }

  /**
   * @brief forInstance<Replacement>() for a const virtual method.
   * @tparam Replacement A free function taking the const object pointer
   * first.
   * @param instance The object to change.
   * @param method The const virtual method to replace.
   * @return The guard; the change lasts while it lives.
   */
  template <auto Replacement, typename Class, typename Base, typename Ret,
            typename... Args>
  [[nodiscard]] static VTableGuard
  forInstance(Class *instance, Ret (Base::*method)(Args...) const) {
    static_assert(std::is_base_of_v<Base, Class>);
    static_assert(
        std::is_same_v<decltype(Replacement), Ret (*)(const Base *, Args...)>,
        "the replacement must be Ret (*)(const Base *, Args...)");
    return forInstanceSlot<Replacement>(static_cast<const Base *>(instance),
                                        slotOf(method));
  }

  /// @brief forInstanceSlot() with the replacement as a template argument:
  /// works on every ABI (see forInstance<Replacement>()).
  /// @tparam Replacement A free function taking the object pointer first.
  /// @param instance The object to change.
  /// @param slot The index of the virtual function.
  /// @return The guard; the change lasts while it lives.
  template <auto Replacement, typename Class>
  [[nodiscard]] static VTableGuard forInstanceSlot(Class *instance,
                                                   std::size_t slot) {
    static_assert(
        std::is_convertible_v<Class *, detail::ThunkInstance<Replacement> *>,
        "the replacement must take the instance pointer first");
    return installInInstance(instance, slot, detail::thunkEntry<Replacement>());
  }

  /**
   * @brief Replaces the slot of `method` in the class's own table: every
   * instance whose dynamic type uses that table is affected, until the
   * guard is destroyed.
   * @param anyInstance An object of the class, to find its table.
   * @param method The virtual method to replace.
   * @param replacement A free function taking the object pointer first.
   * @return The guard; the change lasts while it lives.
   */
  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forClass(Class *anyInstance, Ret (Base::*method)(Args...),
           Ret (*replacement)(Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forClassSlot(static_cast<Base *>(anyInstance), slotOf(method),
                        replacement);
  }

  /**
   * @brief forClass() for a const virtual method.
   * @param anyInstance An object of the class, to find its table.
   * @param method The const virtual method to replace.
   * @param replacement A free function taking the object pointer first.
   * @return The guard; the change lasts while it lives.
   */
  template <typename Class, typename Base, typename Ret, typename... Args>
  [[nodiscard]] static VTableGuard
  forClass(Class *anyInstance, Ret (Base::*method)(Args...) const,
           Ret (*replacement)(const Base *, Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    return forClassSlot(static_cast<const Base *>(anyInstance), slotOf(method),
                        replacement);
  }

  /// @brief forClass() with an explicit slot (see forInstanceSlot()).
  /// @param anyInstance An object of the class, to find its table.
  /// @param slot The index of the virtual function.
  /// @param replacement A free function taking the object pointer first.
  /// @return The guard; the change lasts while it lives.
  /// Does not compile on 32-bit Windows: use the template form there.
  template <typename Class, typename Fn>
  [[nodiscard]] static VTableGuard
  forClassSlot(Class *anyInstance, std::size_t slot, Fn replacement) {
    return installInClass(anyInstance, slot, detail::entryOf(replacement));
  }

  /// @brief forClass() with the replacement as a template argument: works
  /// on every ABI (see forInstance<Replacement>()).
  /// @tparam Replacement A free function taking the object pointer first.
  /// @param anyInstance An object of the class, to find its table.
  /// @param method The virtual method to replace.
  /// @return The guard; the change lasts while it lives.
  template <auto Replacement, typename Class, typename Base, typename Ret,
            typename... Args>
  [[nodiscard]] static VTableGuard forClass(Class *anyInstance,
                                            Ret (Base::*method)(Args...)) {
    static_assert(std::is_base_of_v<Base, Class>);
    static_assert(
        std::is_same_v<decltype(Replacement), Ret (*)(Base *, Args...)>,
        "the replacement must be Ret (*)(Base *, Args...)");
    return forClassSlot<Replacement>(static_cast<Base *>(anyInstance),
                                     slotOf(method));
  }

  /// @brief forClass<Replacement>() for a const virtual method.
  /// @tparam Replacement A free function taking the const object pointer
  /// first.
  /// @param anyInstance An object of the class, to find its table.
  /// @param method The const virtual method to replace.
  /// @return The guard; the change lasts while it lives.
  template <auto Replacement, typename Class, typename Base, typename Ret,
            typename... Args>
  [[nodiscard]] static VTableGuard
  forClass(Class *anyInstance, Ret (Base::*method)(Args...) const) {
    static_assert(std::is_base_of_v<Base, Class>);
    static_assert(
        std::is_same_v<decltype(Replacement), Ret (*)(const Base *, Args...)>,
        "the replacement must be Ret (*)(const Base *, Args...)");
    return forClassSlot<Replacement>(static_cast<const Base *>(anyInstance),
                                     slotOf(method));
  }

  /// @brief forClassSlot() with the replacement as a template argument:
  /// works on every ABI (see forInstance<Replacement>()).
  /// @tparam Replacement A free function taking the object pointer first.
  /// @param anyInstance An object of the class, to find its table.
  /// @param slot The index of the virtual function.
  /// @return The guard; the change lasts while it lives.
  template <auto Replacement, typename Class>
  [[nodiscard]] static VTableGuard forClassSlot(Class *anyInstance,
                                                std::size_t slot) {
    static_assert(
        std::is_convertible_v<Class *, detail::ThunkInstance<Replacement> *>,
        "the replacement must take the instance pointer first");
    return installInClass(anyInstance, slot, detail::thunkEntry<Replacement>());
  }

  /// @brief Moves the change into this guard.
  /// @param other The guard to take it from.
  VTableGuard(VTableGuard &&other) noexcept { *this = std::move(other); }

  /// @brief Restores this guard's change, then takes over `other`'s.
  /// @param other The guard to take it from.
  /// @return This guard.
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

  /// @brief Puts back what was replaced.
  ~VTableGuard() { restore(); }

  /// @brief Puts back what was replaced now, instead of at destruction.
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

  // Points instance's vptr at a copy of its table whose slot is `entry`.
  template <typename Class>
  static VTableGuard installInInstance(Class *instance, std::size_t slot,
                                       void *entry) {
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
    copied[slot] = entry;

    std::memcpy(object, &copied, sizeof(copied));
    guard.Object = object;
    guard.Original = original;
    guard.Installed = copied;
    return guard;
  }

  // Sets slot `slot` of the table of anyInstance's class to `entry`.
  template <typename Class>
  static VTableGuard installInClass(Class *anyInstance, std::size_t slot,
                                    void *entry) {
    static_assert(std::is_polymorphic_v<std::remove_cv_t<Class>>,
                  "VTableGuard needs a class with virtual methods");
    VTableGuard guard;
    const void *object = anyInstance;
    void **table = nullptr;
    std::memcpy(&table, object, sizeof(table));
    void **slotEntry = table + slot;
    guard.Slot = slotEntry;
    guard.SavedEntry = *slotEntry;
    detail::withWritableTable(slotEntry, [&] { *slotEntry = entry; });
    return guard;
  }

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

// VTableGuard: replacing a virtual method for one instance (forInstance) or
// for a whole class (forClass), and putting it back.
#define CEST_MAIN
#include <cest.hpp>
#include <mocks.hpp>

#include <stdexcept>
#include <typeinfo>

// The classes have external linkage, like classes declared in a header. In
// an anonymous namespace the compiler would see that nothing derives from
// them, and call their methods directly instead of through the table.
namespace vtable_guard_test {

struct Service {
  virtual ~Service() = default;
  virtual int fetch(int x) { return x; }
  virtual int version() const { return 1; }
  int Base = 100;
};

struct CachedService : Service {
  int fetch(int x) override { return x + 1; }
};

// Only forClass touches this class, so a failure there cannot leak into the
// other tests.
struct Clock {
  virtual ~Clock() = default;
  virtual int now() { return 0; }
};

// Virtual table slots: the virtual destructor takes two slots on Itanium and
// one with the MSVC ABI.
constexpr std::size_t FetchSlot = CEST_VTABLE_MSVC_ABI ? 1 : 2;
constexpr std::size_t VersionSlot = FetchSlot + 1;
[[maybe_unused]] constexpr std::size_t NowSlot = FetchSlot;

} // namespace vtable_guard_test

namespace {

using namespace vtable_guard_test;

// Called through a reference and never inlined, so the call goes through
// the virtual table.
CEST_NOINLINE int callFetch(Service &s, int x) { return s.fetch(x); }
CEST_NOINLINE int callVersion(const Service &s) { return s.version(); }
CEST_NOINLINE int callNow(Clock &c) { return c.now(); }

int fakeFetch(Service *self, int x) { return self->Base + x; }
int fakeVersion(const Service *) { return 2; }
int fakeNow(Clock *) { return 42; }

template <typename Class, typename Method, typename Fn>
cest::VTableGuard patchInstance(Class *instance, Method method,
                                std::size_t slot, Fn replacement) {
#if CEST_VTABLE_MSVC_ABI
  (void)method;
  return cest::VTableGuard::forInstanceSlot(instance, slot, replacement);
#else
  (void)slot;
  return cest::VTableGuard::forInstance(instance, method, replacement);
#endif
}

} // namespace

TEST_SUITE("VTableGuard") {
  cest::describe("forInstance", []() {
    cest::it("replaces the method of one instance only", []() {
      Service patched;
      Service sibling;
      {
        auto guard =
            patchInstance(&patched, &Service::fetch, FetchSlot, &fakeFetch);
        cest::expect(callFetch(patched, 5)).toBe(105);
        cest::expect(callFetch(sibling, 5)).toBe(5);
      }
      cest::expect(callFetch(patched, 5)).toBe(5);
    });

    cest::it("passes the instance to the replacement", []() {
      Service a;
      a.Base = 7;
      auto guard = patchInstance(&a, &Service::fetch, FetchSlot, &fakeFetch);
      cest::expect(callFetch(a, 1)).toBe(8);
    });

    cest::it("leaves the other virtual methods alone", []() {
      Service s;
      auto guard = patchInstance(&s, &Service::fetch, FetchSlot, &fakeFetch);
      cest::expect(callVersion(s)).toBe(1);
    });

    cest::it("replaces a const method", []() {
      Service s;
      auto guard =
          patchInstance(&s, &Service::version, VersionSlot, &fakeVersion);
      cest::expect(callVersion(s)).toBe(2);
      cest::expect(callFetch(s, 3)).toBe(3);
    });

    cest::it("works on a derived instance", []() {
      CachedService cached;
      CachedService other;
      auto guard = patchInstance(static_cast<Service *>(&cached),
                                 &Service::fetch, FetchSlot, &fakeFetch);
      cest::expect(callFetch(cached, 1)).toBe(101);
      cest::expect(callFetch(other, 1)).toBe(2);
    });

    cest::it("keeps typeid and dynamic_cast working", []() {
      CachedService cached;
      Service &asBase = cached;
      auto guard =
          patchInstance(&asBase, &Service::fetch, FetchSlot, &fakeFetch);
      cest::expect(typeid(asBase) == typeid(CachedService)).toBe(true);
      cest::expect(dynamic_cast<CachedService *>(&asBase) == &cached)
          .toBe(true);
    });

    cest::it("restores early with restore(), and moves", []() {
      Service s;
      auto guard = patchInstance(&s, &Service::fetch, FetchSlot, &fakeFetch);
      cest::VTableGuard moved = std::move(guard);
      cest::expect(callFetch(s, 1)).toBe(101);
      moved.restore();
      cest::expect(callFetch(s, 1)).toBe(1);
    });

    cest::it("accepts an explicit slot on every ABI", []() {
      Service s;
      auto guard =
          cest::VTableGuard::forInstanceSlot(&s, FetchSlot, &fakeFetch);
      cest::expect(callFetch(s, 2)).toBe(102);
    });

    cest::it("rejects a slot past the end of what can be copied", []() {
      Service s;
      cest::expect(cest::Void([&] {
        auto guard = cest::VTableGuard::forInstanceSlot(&s, 100000, &fakeFetch);
      })).toThrow();
    });
  });

  cest::describe("forClass", []() {
    cest::it("replaces the method of every instance, then restores it", []() {
      Clock a;
      Clock b;
      {
#if CEST_VTABLE_MSVC_ABI
        auto guard = cest::VTableGuard::forClassSlot(&a, NowSlot, &fakeNow);
#else
                 auto guard =
                     cest::VTableGuard::forClass(&a, &Clock::now, &fakeNow);
#endif
        cest::expect(callNow(a)).toBe(42);
        cest::expect(callNow(b)).toBe(42);
        Clock created;
        cest::expect(callNow(created)).toBe(42);
      }
      cest::expect(callNow(a)).toBe(0);
      cest::expect(callNow(b)).toBe(0);
    });
  });

#if !CEST_VTABLE_MSVC_ABI
  cest::describe("slot detection (Itanium ABI)", []() {
    cest::it("reads the slot from the member pointer", []() {
      cest::expect(cest::detail::virtualSlot(&Service::fetch)).toBe(FetchSlot);
      cest::expect(cest::detail::virtualSlot(&Service::version))
          .toBe(VersionSlot);
    });

    cest::it("rejects a non-virtual method", []() {
      struct Plain {
        int value() { return 1; }
      };
      cest::expect(cest::Void([] {
        (void)cest::detail::virtualSlot(&Plain::value);
      })).toThrow();
    });
  });
#endif
}

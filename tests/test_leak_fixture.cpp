// Not a test itself: tests/CMakeLists.txt runs this binary with and without
// --detect-leaks (see the "leaks_" tests). The "leaked" blocks are kept in
// a global array, so they are reachable at exit and LeakSanitizer stays
// quiet: only the per-test count sees them.
#define CEST_MAIN
#define CEST_LEAK_DETECTION
#include <cest.hpp>

#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

void *GKept[16];
int GKeptCount = 0;

template <typename T> T *keep(T *p) {
  GKept[GKeptCount++] = p;
  return p;
}

struct alignas(64) Aligned {
  char Bytes[64];
};

int *GFromBefore = new int(3); // Allocated before any test.
// Sizes no allocator can give, opaque so that the compiler does not reject
// the calls that use them.
[[maybe_unused]] volatile std::size_t GTooLarge = SIZE_MAX - 8;
[[maybe_unused]] volatile std::size_t GHalfMemory = SIZE_MAX / 2;
int *GShared = nullptr; // Allocated in beforeEach, freed in afterEach.

} // namespace

TEST_SUITE("leak fixture") {
  cest::describe("leaks", []() {
    cest::it("keeps one int", []() { keep(new int(1)); });

    cest::it("keeps an array, a nothrow and an aligned block", []() {
      keep(new int[3]);
      keep(new (std::nothrow) int(2));
      keep(new Aligned());
    });

    cest::it("is not checked when asked", []() { keep(new int(4)); },
             {.DetectLeaks = false});
  });

  cest::describe("balanced", []() {
    cest::beforeEach([]() { GShared = new int(5); });
    cest::afterEach([]() { delete GShared; });

    cest::it("frees everything it allocates", []() {
      std::vector<std::string> words{"a long string that does not fit SSO",
                                     "another one, also long enough"};
      words.push_back(std::string(100, 'x'));
      auto unique = std::make_unique<int[]>(10);
      delete new Aligned();
      delete[] new int[7];
      delete new (std::nothrow) int(1);
      ::operator delete(::operator new(24), std::size_t(24));
      // Every other replaceable form, called directly.
      const auto a64 = std::align_val_t(64);
      ::operator delete[](::operator new[](24), std::size_t(24));
      ::operator delete(::operator new(8), std::nothrow);
      ::operator delete[](::operator new[](8, std::nothrow), std::nothrow);
      delete[] new Aligned[2];
      ::operator delete(::operator new(16, a64), std::size_t(16), a64);
      ::operator delete[](::operator new[](16, a64), std::size_t(16), a64);
      ::operator delete(::operator new(16, a64, std::nothrow), a64,
                        std::nothrow);
      ::operator delete[](::operator new[](16, a64, std::nothrow), a64,
                          std::nothrow);
      cest::expect(*GShared).toBe(5);
    });

    cest::it("fails cleanly out of memory", []() {
#ifndef CEST_UNDER_ALLOCATOR_SANITIZER_
      // Too large for the header: refused before malloc.
      cest::expect(::operator new(GTooLarge, std::nothrow) == nullptr)
          .toBe(true);
      cest::expect(cest::Void([] {
        ::operator delete(::operator new(GTooLarge));
      })).toThrowType<std::bad_alloc>();
      // malloc fails: the new_handler runs, and may give up...
      static int calls = 0;
      std::set_new_handler([] {
        ++calls;
        std::set_new_handler(nullptr);
      });
      cest::expect(::operator new[](GHalfMemory, std::nothrow) == nullptr)
          .toBe(true);
      cest::expect(calls).toBe(1);
      // ...or throw, which a nothrow form turns into nullptr.
      std::set_new_handler([] { throw std::bad_alloc(); });
      cest::expect(::operator new(GHalfMemory, std::align_val_t(64),
                                  std::nothrow) == nullptr)
          .toBe(true);
      std::set_new_handler(nullptr);
#endif
    });

    cest::it("frees memory allocated before the test", []() {
      delete GFromBefore;
      GFromBefore = nullptr;
    });
  });

  cest::describe("forced", []() {
    cest::it("is checked without --detect-leaks", []() { keep(new int(6)); },
             {.DetectLeaks = true});
  });

  cest::describe("failing", []() {
    cest::it("reports its failure, not a leak", []() {
      keep(new int(7));
      cest::expect(1).toBe(2);
    });
  });
}

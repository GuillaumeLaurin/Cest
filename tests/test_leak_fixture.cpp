// Not a test itself: tests/CMakeLists.txt runs this binary with and without
// --detect-leaks (see the "leaks_" tests). The "leaked" blocks are kept in
// a global array, so they are reachable at exit and LeakSanitizer stays
// quiet: only the per-test count sees them.
#define CEST_MAIN
#define CEST_LEAK_DETECTION
#include <cest.hpp>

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
int *GShared = nullptr;        // Allocated in beforeEach, freed in afterEach.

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
      cest::expect(*GShared).toBe(5);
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

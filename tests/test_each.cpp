// it.each / describe.each: one test or describe block per row.
#include "cest/core.hpp"

#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {
int GTupleRowsRan = 0;
std::vector<std::string> GBackendsSeen;
} // namespace

TEST_SUITE("it.each") {
  cest::describe("tuple rows", []() {
    using Row = std::tuple<int, int, int>;
    cest::it.each<Row>({{1, 1, 2}, {2, 3, 5}, {-1, 1, 0}})(
        "adds {0} + {1} = {2}", [](int a, int b, int sum) {
          ++GTupleRowsRan;
          cest::expect(a + b).toBe(sum);
        });

    // Every row ran as its own test (all three, or one with --exact).
    cest::afterAll([]() { cest::expect(GTupleRowsRan).toBeGreaterThan(0); });
  });

  cest::describe("non-tuple rows", []() {
    cest::it.each<std::string>({"abc", "de"})(
        "{0} is not empty",
        [](const std::string &s) { cest::expect(s.empty()).toBe(false); });
  });

  cest::describe("pair rows", []() {
    cest::it.each<std::pair<std::string, std::size_t>>({{"ab", 2}, {"", 0}})(
        "\"{0}\" has {1} characters", [](const std::string &s, std::size_t n) {
          cest::expect(s.size()).toBe(n);
        });
  });

  cest::describe("a callable that takes the whole tuple", []() {
    cest::it.each<std::tuple<int, int>>({{2, 4}})(
        "{0} doubled is {1}", [](const std::tuple<int, int> &row) {
          cest::expect(std::get<0>(row) * 2).toBe(std::get<1>(row));
        });
  });
}

TEST_SUITE("describe.each") {
  cest::describe.each<std::string>({"sqlite", "postgres"})(
      "{0} backend", [](const std::string &backend) {
        GBackendsSeen.push_back(backend);
        cest::it("knows its backend",
                 [backend]() { cest::expect(backend.empty()).toBe(false); });
      });

  cest::describe("the describe bodies", []() {
    // describe bodies run at registration, once per row.
    cest::it("ran once per row", []() {
      cest::expect(GBackendsSeen)
          .toEqual(std::vector<std::string>{"sqlite", "postgres"});
    });
  });
}

TEST_SUITE("it.each: names") {
  cest::describe("formatRowName", []() {
    using cest::detail::formatRowName;
    const std::vector<std::string> items{"1", "two"};

    cest::it("replaces every placeholder", [items]() {
      cest::expect(formatRowName("{1} and {0} and {1}", items))
          .toBe(std::string("two and 1 and two"));
    });

    cest::it("keeps placeholders past the row and other braces", [items]() {
      cest::expect(formatRowName("{2} {x} {} {", items))
          .toBe(std::string("{2} {x} {} {"));
    });

    cest::it("prints values like failure messages", []() {
      cest::expect(cest::detail::printedRow(std::make_tuple(2, 1.5, 'c')))
          .toEqual(std::vector<std::string>{"2", "1.5", "c"});
    });
  });
}

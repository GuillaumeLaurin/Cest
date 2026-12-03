#include "cest.hpp"

#include <string>
#include <vector>

using namespace cest;

namespace {
struct Basket {
  std::vector<std::string> Items;
  void add(std::string item) { Items.push_back(std::move(item)); }
};
} // namespace

TEST_SUITE("Fixture") {
  describe("Basket", [] {
    // A new Basket is built before every test and destroyed after it.
    auto basket = fixture<Basket>([] { return Basket{}; });

    it("starts empty", [basket] { expect(basket->Items.empty()).toBe(true); });

    it("holds what the test adds", [basket] {
      basket->add("apple");
      expect(basket->Items.size()).toBe(std::size_t(1));
    });

    it("does not leak between tests",
       [basket] { expect(basket->Items.size()).toBe(std::size_t(0)); });
  });
}

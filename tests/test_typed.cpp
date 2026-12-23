// Names of typed tests (it.forTypes / describe.forTypes) and the
// cest::TypeName customisation point. Registration and reporting are
// checked by test_typed_fixture.cpp.
#include "cest/core.hpp"

#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace geo {
struct Point {};
template <typename T, int N> struct Vec {};
} // namespace geo

template <> struct cest::TypeName<geo::Vec<float, 3>> {
  static std::string name() { return "Vec3f"; }
};

namespace {

std::vector<std::string> GVisited;

} // namespace

TEST_SUITE("typed tests") {
  cest::describe("type names", []() {
    cest::it("names built-in and standard types", []() {
      cest::expect(cest::TypeName<int>::name()).toBe(std::string("int"));
      cest::expect(cest::TypeName<long>::name()).toBe(std::string("long"));
      cest::expect(cest::TypeName<unsigned long long>::name())
          .toBe(std::string("unsigned long long"));
      cest::expect(cest::TypeName<std::string>::name())
          .toBe(std::string("std::string"));
    });

    cest::it("names user types without class or struct", []() {
      cest::expect(cest::TypeName<geo::Point>::name())
          .toBe(std::string("geo::Point"));
    });

    cest::it("uses a specialisation of cest::TypeName", []() {
      cest::expect(cest::TypeName<geo::Vec<float, 3>>::name())
          .toBe(std::string("Vec3f"));
      cest::expect(cest::detail::typedName<geo::Vec<float, 3>>("adds"))
          .toBe(std::string("adds <Vec3f>"));
    });

    cest::it("strips MSVC keywords, also inside template arguments", []() {
      cest::expect(cest::detail::stripTypeKeywords(
                       "class std::vector<struct geo::Point,class "
                       "std::allocator<struct geo::Point> >"))
          .toBe(std::string(
              "std::vector<geo::Point,std::allocator<geo::Point> >"));
      cest::expect(cest::detail::stripTypeKeywords("my_class mystruct x"))
          .toBe(std::string("my_class mystruct x"));
    });
  });

  cest::describe("type lists", []() {
    cest::it("visits each type, in order", []() {
      GVisited.clear();
      cest::detail::forEachType<int, char, geo::Point>(
          []<typename T>() { GVisited.push_back(cest::TypeName<T>::name()); });
      cest::expect(GVisited).toEqual(
          std::vector<std::string>{"int", "char", "geo::Point"});
    });

    cest::it("expands a single std::tuple", []() {
      GVisited.clear();
      cest::detail::forEachType<std::tuple<long, bool>>(
          []<typename T>() { GVisited.push_back(cest::TypeName<T>::name()); });
      cest::expect(GVisited).toEqual(std::vector<std::string>{"long", "bool"});
    });
  });

  // Typed tests registered here run as part of this suite.
  cest::describe("registered", []() {
    cest::it.forTypes<int, double>("adds zero", []<typename T>() {
      cest::expect(T{1} + T{0}).toBe(T{1});
    });

    cest::describe.forTypes<std::vector<int>, std::map<int, int>>(
        "container", []<typename C>() {
          cest::it("starts empty",
                   []() { cest::expect(C{}.empty()).toBe(true); });
        });
  });
}

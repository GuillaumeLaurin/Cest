// Edge cases of the matchers and the value printer that the feature tests do
// not reach: negations, null C strings, control characters, empty values.
#include "cest/core.hpp"

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <future>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

/// The message of the assertion `body` makes fail, or "" when it passes.
template <typename F> std::string failureOf(F body) {
  try {
    body();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return std::string();
}

bool has(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

std::future<int> readyValue(int value) {
  std::promise<int> promise;
  promise.set_value(value);
  return promise.get_future();
}

} // namespace

TEST_SUITE("edge cases") {
  cest::describe("string matchers", []() {
    cest::it("negate and fail with C strings and std::string", []() {
      const std::string text = "hello world";
      cest::expect(text).toMatch("world");
      cest::expect(text).Not().toMatch("planet");
      cest::expect(text).Not().toMatch(std::string("planet"));
      cest::expect(text).Not().toStartWith("world");
      cest::expect(text).Not().toStartWith(std::string("world"));
      cest::expect(text).Not().toEndWith("hello");
      cest::expect(text).Not().toEndWith("a suffix longer than the text");
      cest::expect(has(failureOf([&] { cest::expect(text).toMatch("xyz"); }),
                       "toMatch(\"xyz\")"))
          .toBe(true);
      cest::expect(
          has(failureOf([&] { cest::expect(text).toStartWith("world"); }),
              "toStartWith"))
          .toBe(true);
      cest::expect(
          has(failureOf([&] { cest::expect(text).Not().toMatch("hello"); }),
              ".not.toMatch"))
          .toBe(true);
    });

    cest::it("negate a regular expression", []() {
      cest::expect(std::string("abc123")).toMatch(cest::Regex("[0-9]+"));
      cest::expect(std::string("abc")).Not().toMatch(cest::Regex("[0-9]+"));
    });
  });

  cest::describe("printed values", []() {
    cest::it("escape control characters and backslashes", []() {
      const std::string message = failureOf([] {
        cest::expect(std::string("a\tb\rc\\d")).toBe(std::string("x"));
      });
      cest::expect(has(message, "a\\tb\\rc\\\\d")).toBe(true);
    });

    cest::it("print an empty optional and an empty tuple", []() {
      cest::expect(cest::detail::toStringSafe(std::optional<int>{}))
          .toBe(std::string("nullopt"));
      cest::expect(cest::detail::toStringSafe(std::optional<int>{4}))
          .toBe(std::string("4"));
      cest::expect(cest::detail::toStringSafe(std::tuple<>{}))
          .toBe(std::string("()"));
      cest::expect(cest::detail::toStringSafe(std::make_tuple(1, 2)))
          .toBe(std::string("(1, 2)"));
    });

    cest::it("compare and print null C strings", []() {
      const char *null = nullptr;
      const char *text = "a";
      cest::expect(null).toBe(null);
      cest::expect(text).Not().toBe(null);
      cest::expect(null).Not().toBe(text);
      cest::expect(cest::detail::toStringSafe(null))
          .toBe(std::string("nullptr"));
      cest::expect(cest::detail::snapshotText(null))
          .toBe(std::string("nullptr"));
    });
  });

  cest::describe("float shrinking", []() {
    const auto valuesOf = [](const cest::gen::Shrinkable<double> &tree) {
      std::vector<double> out;
      for (const auto &child : tree.shrinks())
        out.push_back(child.value());
      return out;
    };

    cest::it("shrinks NaN and infinities to 0", [valuesOf]() {
      using cest::gen::detail::floatTree;
      for (const double x : {std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity(),
                             -std::numeric_limits<double>::infinity()}) {
        const auto children = valuesOf(floatTree(x));
        cest::expect(children.size()).toBe(size_t(1));
        cest::expect(children[0]).toBeWithinAbsolute(0.0, 0.0);
      }
    });

    cest::it(
        "shrinks to 0, the integral part, then the opposite", [valuesOf]() {
          const auto children = valuesOf(cest::gen::detail::floatTree(-2.5));
          cest::expect(children.size()).toBeGreaterThanOrEqual(size_t(3));
          cest::expect(children[0]).toBeWithinAbsolute(0.0, 0.0);
          cest::expect(children[1]).toBeWithinAbsolute(-2.0, 0.0);
          cest::expect(children[2]).toBeWithinAbsolute(2.5, 0.0);
          // 0 has nothing smaller; a whole number has no integral part to add.
          cest::expect(valuesOf(cest::gen::detail::floatTree(0.0)).empty())
              .toBe(true);
          const auto whole = valuesOf(cest::gen::detail::floatTree(4.0));
          cest::expect(whole[0]).toBeWithinAbsolute(0.0, 0.0);
          cest::expect(whole[1]).toBeWithinAbsolute(2.0, 0.0);
          const auto small = valuesOf(cest::gen::detail::floatTree(0.25));
          cest::expect(small.size()).toBe(size_t(2));
        });

    cest::it("keeps the shrinks of realInRange inside the range", []() {
      cest::gen::Random random(7);
      const auto tree = cest::gen::realInRange(5.0, 6.0)(random, 10);
      for (const auto &child : tree.shrinks()) {
        cest::expect(child.value()).toBeGreaterThanOrEqual(5.0);
        cest::expect(child.value()).toBeLessThan(6.0);
      }
    });

    cest::it("shrinks an optional to nullopt, then its value", []() {
      cest::gen::Random random(3);
      const auto gen = cest::gen::optional(cest::gen::inRange(10, 20));
      for (int i = 0; i < 20; ++i) {
        const auto tree = gen(random, 10);
        if (!tree.value())
          continue;
        const auto children = tree.shrinks();
        cest::expect(children.empty()).toBe(false);
        cest::expect(children[0].value().has_value()).toBe(false);
        for (std::size_t c = 1; c < children.size(); ++c)
          cest::expect(children[c].value().has_value()).toBe(true);
        return;
      }
      throw cest::AssertionError("no value in 20 draws");
    });
  });

  cest::describe("float comparisons", []() {
    cest::it("handle NaN, infinities and zero on either side", []() {
      const double nan = std::numeric_limits<double>::quiet_NaN();
      const double inf = std::numeric_limits<double>::infinity();
      cest::expect(cest::detail::ulpDistance(1.0, nan).has_value()).toBe(false);
      cest::expect(cest::detail::ulpDistance(1.0, inf).has_value()).toBe(false);
      cest::expect(cest::detail::ulpDistance(inf, inf).value_or(9))
          .toBe(std::uint64_t(0));
      cest::expect(cest::detail::ulpDistance(-1.0, 0.0).has_value()).toBe(true);
      cest::expect(cest::detail::ulpDistance(0.0, -1.0).has_value()).toBe(true);
      cest::expect(cest::detail::saturatingMul(0, ~std::uint64_t(0)))
          .toBe(std::uint64_t(0));
      cest::expect(cest::detail::saturatingMul(3, 4)).toBe(std::uint64_t(12));
    });
  });

  cest::describe("reporter escaping", []() {
    cest::it("escapes every special character for XML", []() {
      cest::expect(cest::reporters::JUnitReporter::escape(
                       std::string("<a&b>\"'\n\r\t\x01\x7F\xC3\xA9")))
          .toBe(std::string("&lt;a&amp;b&gt;&quot;&apos;&#10;&#13;&#9;??"
                            "\xC3\xA9"));
    });

    cest::it("escapes workflow commands and TAP descriptions", []() {
      using cest::reporters::GitHubReporter;
      cest::expect(GitHubReporter::escapeData("50%\r\nx"))
          .toBe(std::string("50%25%0D%0Ax"));
      cest::expect(GitHubReporter::escapeProperty("a:b,c"))
          .toBe(std::string("a%3Ab%2Cc"));
      cest::expect(cest::reporters::TapReporter::escapeDescription("a#b\\c\nd"))
          .toBe(std::string("a\\#b\\\\c d"));
    });
  });

  cest::describe("workspace-relative paths", []() {
    cest::it("strip the workspace only at a directory boundary", []() {
      using cest::reporters::GitHubReporter;
      cest::expect(GitHubReporter::relativeTo("/w/src/a.cpp", "/w//"))
          .toBe(std::string("src/a.cpp"));
      cest::expect(GitHubReporter::relativeTo("C:\\w\\a.cpp", "C:\\w"))
          .toBe(std::string("a.cpp"));
      cest::expect(GitHubReporter::relativeTo("/wx/a.cpp", "/w"))
          .toBe(std::string("/wx/a.cpp"));
      cest::expect(GitHubReporter::relativeTo("/w", "/w"))
          .toBe(std::string("/w"));
      cest::expect(GitHubReporter::relativeTo("/v/a.cpp", "/w"))
          .toBe(std::string("/v/a.cpp"));
      cest::expect(GitHubReporter::relativeTo("a.cpp", ""))
          .toBe(std::string("a.cpp"));
    });
  });

  cest::describe("failure locations", []() {
    using cest::reporters::RecordReporter;

    cest::it("take the last well-formed location line", []() {
      const auto [text, where] = RecordReporter::splitLocation(
          "expect(1).toBe(2)\n  at a.cpp:3\n  at b.cpp:7");
      cest::expect(where.has_value()).toBe(true);
      cest::expect(where->File).toBe(std::string("b.cpp"));
      cest::expect(where->Line).toBe(7L);
      cest::expect(text).toBe(std::string("expect(1).toBe(2)\n  at a.cpp:3"));
    });

    cest::it("ignore lines that only look like locations", []() {
      for (const std::string &message :
           {std::string("at a.cpp:"), std::string("at :12"),
            std::string("at a.cpp:1x"), std::string("near a.cpp:3"),
            std::string("no location")}) {
        const auto [text, where] = RecordReporter::splitLocation(message);
        cest::expect(where.has_value()).toBe(false);
        cest::expect(text).toBe(message);
      }
    });

    cest::it("keep a location that is not on the last line", []() {
      const auto [text, where] =
          RecordReporter::splitLocation("soft\n  at a.cpp:3\nhard failure");
      cest::expect(where.has_value()).toBe(true);
      cest::expect(text).toBe(std::string("soft\n  at a.cpp:3\nhard failure"));
    });
  });

  cest::describe("process names", []() {
    cest::it("name every signal a child can die of", []() {
      using cest::utils::signalName;
#if defined(_WIN32)
      const int signals[] = {2, 4, 8, 11, 15, 22};
      const char *names[] = {"SIGINT",  "SIGILL",  "SIGFPE",
                             "SIGSEGV", "SIGTERM", "SIGABRT"};
#else
      const int signals[] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL,
                             SIGBUS,  SIGKILL, SIGTERM, SIGINT};
      const char *names[] = {"SIGSEGV", "SIGABRT", "SIGFPE",  "SIGILL",
                             "SIGBUS",  "SIGKILL", "SIGTERM", "SIGINT"};
#endif
      for (std::size_t i = 0; i < std::size(signals); ++i)
        cest::expect(signalName(signals[i])).toBe(std::string(names[i]));
      cest::expect(signalName(77)).toBe(std::string("signal 77"));
    });

#if defined(_WIN32)
    cest::it("name the Windows exceptions", []() {
      using cest::utils::exceptionName;
      for (const std::uint32_t code :
           {0xC0000005u, 0xC00000FDu, 0xC0000094u, 0xC000001Du, 0xC0000409u,
            0xC0000374u, 0x80000003u})
        cest::expect(exceptionName(code).find("(0x") != std::string::npos)
            .toBe(true);
      cest::expect(exceptionName(0xC0001234u).find('('))
          .toBe(std::string::npos);
    });
#endif
  });

  cest::describe("more command line errors", []() {
    cest::it("reject non-numeric counts", []() {
      const auto parse = [](std::vector<std::string> args) {
        std::vector<const char *> argv{"cest"};
        for (const auto &a : args)
          argv.push_back(a.c_str());
        return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
      };
      cest::expect(parse({"--cest-death-child=x"}).Error.empty()).toBe(false);
      cest::expect(parse({"--repeat=x"}).Error.empty()).toBe(false);
      cest::expect(parse({"--exclude", "a"}).Error.empty()).toBe(true);
      cest::expect(parse({"--reporter=junit", "--output=a.xml"}).Error.empty())
          .toBe(true);
    });
  });

  cest::describe("futures", []() {
    cest::it("fail on a future without a shared state", []() {
      cest::expect(has(failureOf([] {
                         std::future<int> empty;
                         cest::expect(empty).rejectsWith<std::runtime_error>();
                       }),
                       "the future has no shared state"))
          .toBe(true);
      cest::expect(has(failureOf([] {
                         std::future<int> empty;
                         cest::expect(empty).resolvesTo(1);
                       }),
                       "no shared state"))
          .toBe(true);
    });

    cest::it("report a negated predicate that holds", []() {
      cest::expect(
          has(failureOf([] {
                cest::expect(readyValue(8)).Not().resolvesToSatisfy([](int v) {
                  return v % 2 == 0;
                });
              }),
              "resolved to 8"))
          .toBe(true);
    });
  });
}

TEST_SUITE("registration while the tests run") {
  static const auto messageOf = [](const cest::Void &function) -> std::string {
    try {
      function();
    } catch (const std::logic_error &e) {
      return e.what();
    }
    return "nothing was thrown";
  };

  cest::describe("inside a test", []() {
    cest::it("is refused with the name of the test", []() {
      cest::expect(messageOf([]() { cest::it("lost", []() {}); }))
          .toBe("cest: it() was called inside the test \"inside a test.is "
                "refused with the name of the test\"; call it in a describe or "
                "a TEST_SUITE");
    });

    cest::it("is refused for every function that registers", []() {
      const auto refuses = [](const std::string &name,
                              const cest::Void &function) {
        cest::expect(messageOf(function))
            .toStartWith("cest: " + name + " was called inside the test");
      };
      refuses("it()", []() { cest::it.skip("lost", []() {}); });
      refuses("it()", []() { cest::it.only("lost", []() {}); });
      refuses("it()", []() { cest::it.todo("lost"); });
      refuses("it()", []() { cest::it.each<int>({1})("lost", [](int) {}); });
      refuses("describe()", []() { cest::describe("lost", []() {}); });
      refuses("describe()", []() { cest::describe.only("lost", []() {}); });
      refuses("beforeAll()", []() { cest::beforeAll([]() {}); });
      refuses("afterAll()", []() { cest::afterAll([]() {}); });
      refuses("beforeEach()", []() { cest::beforeEach([]() {}); });
      refuses("afterEach()", []() { cest::afterEach([]() {}); });
      refuses("setTags()", []() { cest::setTags({"lost"}); });
      refuses("setTimeout()",
              []() { cest::setTimeout(std::chrono::milliseconds(1)); });
    });
  });

  cest::describe("inside a hook", []() {
    static std::string message;
    cest::beforeAll([]() {
      message = messageOf([]() { cest::describe("lost", []() {}); });
    });
    cest::it("is refused with the name of the hook", []() {
      cest::expect(message).toBe("cest: describe() was called inside the "
                                 "beforeAll hook; call it in a describe or a "
                                 "TEST_SUITE");
    });
  });
}

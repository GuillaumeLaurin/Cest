// --list-tests / --exact parsing, the listing format, and the Windows
// command-line splitting behind cest::cli::utf8Arguments.
#include "cest/core.hpp"

#include <sstream>
#include <string>
#include <vector>

namespace {

cest::cli::Options parseArgs(const std::vector<std::string> &args) {
  std::vector<const char *> argv{"cest"};
  for (const auto &a : args)
    argv.push_back(a.c_str());
  return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
}

std::string printed(const std::vector<cest::Runner::ListedTest> &tests,
                    cest::cli::ListFormat format) {
  std::ostringstream os;
  cest::Runner::printTests(os, tests, format);
  return os.str();
}

} // namespace

TEST_SUITE("test discovery") {
  cest::describe("--list-tests", []() {
    cest::it("defaults to text", []() {
      cest::expect(parseArgs({"--list-tests"}).List ==
                   cest::cli::ListFormat::Text)
          .toBe(true);
    });

    cest::it("accepts text and json", []() {
      cest::expect(parseArgs({"--list-tests=text"}).List ==
                   cest::cli::ListFormat::Text)
          .toBe(true);
      cest::expect(parseArgs({"--list-tests=json"}).List ==
                   cest::cli::ListFormat::Json)
          .toBe(true);
    });

    cest::it("rejects another format", []() {
      cest::expect(parseArgs({"--list-tests=xml"}).Error.empty()).toBe(false);
    });

    cest::it("is off by default", []() {
      cest::expect(parseArgs({}).List == cest::cli::ListFormat::None)
          .toBe(true);
    });
  });

  cest::describe("--exact", []() {
    cest::it("takes the path as is, in both spellings", []() {
      cest::expect(parseArgs({"--exact=a.b (c) [d]"}).Exact)
          .toBe(std::string("a.b (c) [d]"));
      cest::expect(parseArgs({"--exact", "a.b"}).Exact)
          .toBe(std::string("a.b"));
    });

    cest::it("needs a path", []() {
      cest::expect(parseArgs({"--exact="}).Error.empty()).toBe(false);
    });

    cest::it("cannot be combined with --filter", []() {
      cest::expect(parseArgs({"--exact=a", "--filter=a"}).Error.empty())
          .toBe(false);
    });
  });

  cest::describe("printTests", []() {
    const std::vector<cest::Runner::ListedTest> tests{
        {"a.first", "a.cpp", false, false},
        {"a.\"quoted\"\\path", "dir\\b.cpp", true, false},
        {"a.later", "a.cpp", false, false, true, false},
        {"a.bug", "a.cpp", false, false, false, true, {"slow", "q\""}},
    };

    cest::it("prints one path per line as text, tags after it", [tests]() {
      cest::expect(printed(tests, cest::cli::ListFormat::Text))
          .toBe(std::string("a.first\na.\"quoted\"\\path\na.later\n"
                            "a.bug  [slow, q\"]\n"));
    });

    cest::it("prints escaped JSON", [tests]() {
      const auto entry = [](const std::string &head, const char *todo,
                            const char *failing, const char *tags) {
        return "  {" + head + ", \"focused\": false, \"todo\": " + todo +
               ", \"failing\": " + failing + ", \"tags\": " + tags + "}";
      };
      cest::expect(printed(tests, cest::cli::ListFormat::Json))
          .toBe("{\"tests\": [\n" +
                entry("\"path\": \"a.first\", \"file\": \"a.cpp\", "
                      "\"skipped\": false",
                      "false", "false", "[]") +
                ",\n" +
                entry("\"path\": \"a.\\\"quoted\\\"\\\\path\", \"file\": "
                      "\"dir\\\\b.cpp\", \"skipped\": true",
                      "false", "false", "[]") +
                ",\n" +
                entry("\"path\": \"a.later\", \"file\": \"a.cpp\", "
                      "\"skipped\": false",
                      "true", "false", "[]") +
                ",\n" +
                entry("\"path\": \"a.bug\", \"file\": \"a.cpp\", "
                      "\"skipped\": false",
                      "false", "true", "[\"slow\", \"q\\\"\"]") +
                "\n]}\n");
    });

    cest::it("prints an empty JSON list", []() {
      cest::expect(printed({}, cest::cli::ListFormat::Json))
          .toBe(std::string("{\"tests\": []}\n"));
    });

    cest::it("escapes control characters in JSON", []() {
      cest::expect(cest::detail::jsonEscape("a\tb\n\r\x01"))
          .toBe(std::string("a\\tb\\n\\r\\u0001"));
    });
  });

#if defined(_WIN32)
  cest::describe("Windows command line", []() {
    using cest::cli::detail::splitCommandLine;
    using Args = std::vector<std::wstring>;

    cest::it("splits on spaces and keeps quoted spaces", []() {
      cest::expect(splitCommandLine(LR"(prog.exe a "b c" d)") ==
                   Args{L"prog.exe", L"a", L"b c", L"d"})
          .toBe(true);
    });

    cest::it("reads a quoted program name without backslash rules", []() {
      cest::expect(splitCommandLine(LR"("C:\dir name\prog.exe" x)") ==
                   Args{LR"(C:\dir name\prog.exe)", L"x"})
          .toBe(true);
    });

    cest::it("applies the backslash and quote rules", []() {
      // a\\\"b -> a\"b ; "a\\" -> a\ ; a\b -> a\b ; "a""b" -> a"b
      cest::expect(splitCommandLine(LR"(p a\\\"b "a\\" a\b "a""b")") ==
                   Args{L"p", LR"(a\"b)", LR"(a\)", LR"(a\b)", L"a\"b"})
          .toBe(true);
    });

    cest::it("keeps an empty quoted argument", []() {
      cest::expect(splitCommandLine(LR"(p "" x)") == Args{L"p", L"", L"x"})
          .toBe(true);
    });

    cest::it("converts to UTF-8", []() {
      cest::expect(cest::cli::detail::toUtf8(L"caf\u00e9"))
          .toBe(std::string("caf\xc3\xa9"));
    });
  });
#endif
}

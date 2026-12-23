#include "cest.hpp"

#include <map>
#include <string>
#include <vector>

using namespace cest;

namespace {
/// The message of the AssertionError thrown by `body`, or "" if none.
std::string messageOf(const std::function<void()> &body) {
  try {
    body();
  } catch (const AssertionError &e) {
    return e.what();
  }
  return std::string();
}

bool has(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}
} // namespace

TEST_SUITE("assertion diffs") {
  describe("long strings", [] {
    const std::string base = "the quick brown fox jumps over the lazy dog";

    it("show the first difference with a caret", [base] {
      std::string other = base;
      other[20] = 'X';
      const std::string msg = messageOf([&] { expect(other).toBe(base); });
      expect(has(msg, "first difference at index 20")).toBe(true);
      expect(has(msg, "expected: \"")).toBe(true);
      expect(has(msg, "received: \"")).toBe(true);
      expect(has(msg, "^")).toBe(true);
    });

    it("align the caret under the differing character", [base] {
      std::string other = base;
      other[10] = 'X';
      const std::string msg = messageOf([&] { expect(other).toBe(base); });
      const auto recv = msg.find("received: \"");
      const auto caret = msg.find('^');
      const auto lineStart = msg.rfind('\n', recv) + 1;
      const auto caretLineStart = msg.rfind('\n', caret) + 1;
      // Column of the differing character on the "received" line.
      const auto col = msg.find('X', recv) - lineStart;
      expect(caret - caretLineStart).toBe(col);
    });

    it("show control characters escaped, the caret still aligned", [] {
      const std::string expected =
          "col\tone\tcol two and some more text after it";
      std::string received = expected;
      received[12] = 'X';
      const std::string msg =
          messageOf([&] { expect(received).toBe(expected); });
      const auto recv = msg.find("received: \"");
      const auto lineStart = msg.rfind('\n', recv) + 1;
      const auto lineEnd = msg.find('\n', recv);
      const std::string line = msg.substr(lineStart, lineEnd - lineStart);
      expect(has(line, "col\\tone\\tcol Xwo")).toBe(true);
      expect(has(line, "\t")).toBe(false);
      const auto caret = msg.find('^');
      const auto caretLineStart = msg.rfind('\n', caret) + 1;
      expect(caret - caretLineStart).toBe(msg.find('X', recv) - lineStart);
    });

    it("keep each line of a multi-line diff on one line", [] {
      const std::string msg = messageOf([] {
        expect(std::string("a\r\nb\tc\n")).toBe(std::string("a\r\nb c\n"));
      });
      expect(has(msg, "- expected: b c\n")).toBe(true);
      expect(has(msg, "+ received: b\\tc")).toBe(true);
    });

    it("elide the surroundings of a far-away difference", [] {
      const std::string a(100, 'a');
      std::string b = a;
      b[60] = 'b';
      const std::string msg = messageOf([&] { expect(a).toBe(b); });
      expect(has(msg, "first difference at index 60")).toBe(true);
      expect(has(msg, "\xE2\x80\xA6")).toBe(true);
    });

    it("report a string that is a prefix of the other", [base] {
      const std::string msg =
          messageOf([&] { expect(base).toBe(base + " and more"); });
      expect(
          has(msg, "first difference at index " + std::to_string(base.size())))
          .toBe(true);
    });

    it("also apply to toEqual and toStrictEqual", [base] {
      const std::string other = base + "!";
      expect(has(messageOf([&] { expect(other).toEqual(base); }),
                 "first difference"))
          .toBe(true);
      expect(has(messageOf([&] { expect(other).toStrictEqual(base); }),
                 "first difference"))
          .toBe(true);
    });

    it("leave short strings alone", [] {
      const std::string msg = messageOf(
          [] { expect(std::string("abc")).toBe(std::string("abd")); });
      expect(has(msg, "first difference")).toBe(false);
      expect(has(msg, "expect(\"abc\").toBe(\"abd\")")).toBe(true);
    });

    it("compare multi-line strings line by line", [] {
      const std::string a = "line one\nline two\nline three\n";
      const std::string b = "line one\nline 2\nline three\n";
      const std::string msg = messageOf([&] { expect(a).toBe(b); });
      expect(has(msg, "line 2, column 6")).toBe(true);
      expect(has(msg, "- expected: line 2")).toBe(true);
      expect(has(msg, "+ received: line two")).toBe(true);
    });

    it("still pass when equal", [base] {
      expect(base).toBe(base);
      expect(base).Not().toBe(base + "!");
    });
  });

  describe("containers", [] {
    it("name the first mismatching vector index", [] {
      const std::string msg = messageOf([] {
        expect(std::vector<int>{1, 2, 3}).toEqual(std::vector<int>{1, 9, 3});
      });
      expect(has(msg, "first mismatch at index 1: got 2, expected 9"))
          .toBe(true);
    });

    it("report a size mismatch", [] {
      const std::string msg = messageOf([] {
        expect(std::vector<int>{1, 2}).toBe(std::vector<int>{1, 2, 3});
      });
      expect(has(msg, "size mismatch: got 2, expected 3")).toBe(true);
    });

    it("name the mismatching map key", [] {
      const std::map<std::string, int> a{{"a", 1}, {"b", 2}};
      const std::map<std::string, int> b{{"a", 1}, {"b", 3}};
      const std::string msg = messageOf([&] { expect(a).toEqual(b); });
      expect(has(msg, "key \"b\"")).toBe(true);
      expect(has(msg, "got {\"b\": 2}, expected {\"b\": 3}")).toBe(true);
    });

    it("keep equality semantics", [] {
      expect(std::vector<int>{1, 2}).toEqual(std::vector<int>{1, 2});
      expect(std::vector<int>{1, 2}).Not().toEqual(std::vector<int>{2, 1});
    });
  });

  describe("truncation", [] {
    it("cuts very long strings with an N more marker", [] {
      const std::string big(1000, 'a');
      const std::string msg = messageOf([&] { expect(big).toBe("b"); });
      // 1000 characters, plus the two quotes, cut after 500.
      expect(has(msg, "\xE2\x80\xA6 (502 more)")).toBe(true);
      expect(msg.size() < std::size_t(1200)).toBe(true);
    });

    it("cuts very long containers by element count", [] {
      const std::vector<int> big(1000, 7);
      const std::string msg =
          messageOf([&] { expect(big).toBe(std::vector<int>{}); });
      expect(has(msg, "\xE2\x80\xA6 (")).toBe(true);
      expect(has(msg, " more)")).toBe(true);
      expect(msg.size() < std::size_t(1500)).toBe(true);
    });

    it("never splits a UTF-8 character", [] {
      std::string text;
      for (int i = 0; i < 400; ++i)
        text += "\xC3\xA9"; // é, 800 bytes
      const std::string cut = detail::truncateValue(text);
      const auto marker = cut.find("\xE2\x80\xA6");
      expect(marker % 2).toBe(std::size_t(0));
    });
  });
}

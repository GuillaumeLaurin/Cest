#define CEST_MAIN
#include "cest/core.hpp"

TEST_SUITE("it.only - focus mode") {
  cest::describe("only the focused test runs", []() {
    static int ran = 0;

    cest::it("normal test — should be skipped in focus mode", []() { ++ran; });

    cest::it.only("focused test — must run", []() {
      ++ran;
      cest::expect(ran).toBe(1);
    });
  });
}

TEST_SUITE("describe.only - focus mode on suite") {
  cest::describe("skipped suite — not focused", []() {
    cest::it("must not run", []() { cest::expect(true).toBeFalsy(); });
  });

  cest::describe.only("focused suite - must run", []() {
    cest::it("runs normally", []() { cest::expect(42).toBe(42); });

    cest::it("also runs", []() {
      cest::expect(std::string("hello")).toBe(std::string("hello"));
    });
  });
}

TEST_SUITE("nested describe.only - nested focus mode") {
  cest::describe("skipped suite — not focused", []() {
    cest::it("must not run", []() { cest::expect(true).toBeFalsy(); });
  });

  cest::describe.only("focused suite - must run", []() {
    cest::it("unfocussed test - must run",
             []() { cest::expect(true).toBe(true); });

    cest::describe("unfocussed suite - must run", []() {
      cest::it("must run", []() { cest::expect(true).Not().toBe(false); });
    });

    cest::describe.only("focused suite - must run", []() {
      cest::it("unfocussed test - must run",
               []() { cest::expect(true).toBeTruthy(); });

      cest::describe.only("focused suite - must run", []() {
        cest::it.only("focused test - must run",
                      []() { cest::expect(1).toBeTruthy(); });
        cest::it("sibling of it.only - must not run",
                 []() { cest::expect(true).toBeFalsy(); });

        cest::describe.only("focused suite - must also run", []() {
          cest::it("unfocussed test - must also run",
                   []() { cest::expect(0).Not().toBeTruthy(); });
          cest::it("unfocussed test - must also run ",
                   []() { cest::expect(1).Not().toBeFalsy(); });

          cest::describe("unfocussed suite - must also run", []() {
            cest::it("must run", []() {
              cest::expect(std::string("hello")).toBe(std::string("hello"));
            });
          });
        });
      });
    });
  });
}
// Second file of the root-level fixture (see test_root_level.cpp): the
// beforeEach / afterEach written at the root of the other file must not wrap
// the tests of this one.
#include "cest/core.hpp"

extern bool GRootHookActive;

TEST_SUITE("root level, other file") {
  cest::it("is not wrapped by the other file's hooks",
           []() { cest::expect(GRootHookActive).toBe(false); });
}

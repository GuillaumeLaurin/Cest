#ifndef CEST_MOCKS_HPP
#define CEST_MOCKS_HPP

/**
 * @file mocks.hpp
 * @brief The mocking module: mock functions, spies, hot-patching and vtable
 * guards. Link Cest::Mock (or Cest::MockStrict) to use hot-patching.
 */

#include "cest/macros/attributes.hpp"

#include "cest/mocks/mock.hpp"

#include "cest/mocks/spy.hpp"

#include "cest/mocks/hot_patch.hpp"

#include "cest/mocks/hot_patch_method.hpp"

#include "cest/mocks/vtable_guard.hpp"

#endif // CEST_MOCKS_HPP
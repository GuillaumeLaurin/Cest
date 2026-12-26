#ifndef CEST_MOCKS_PATCH_LIST_HPP
#define CEST_MOCKS_PATCH_LIST_HPP
// -*-- C++ -*- Header-only

/**
 * @file cest/mocks/patch_list.hpp
 * @brief The patches in place, so that the guards of one target can be
 * destroyed in any order.
 */

#include <memory>
#include <mutex>
#include <utility>

namespace cest::detail {

/**
 * @brief The patches in place that save a `Saved` (code bytes, or a table
 * entry), most recent first. The nodes belong to the guards: the list itself
 * allocates nothing, so it is not a leak for --detect-leaks.
 */
template <typename Saved> class PatchList {
public:
  /// @brief One patch, owned by its guard.
  struct Patch {
    void *Target;   ///< What is patched.
    Saved Original; ///< What to put back.
    Patch *Older;   ///< The patch installed before this one, on any target.
  };

  /// @brief Records a patch that was just installed.
  /// @param target What is patched.
  /// @param original What the patch replaced.
  /// @return The patch, to give back to remove().
  static std::unique_ptr<Patch> add(void *target, Saved original) {
    const std::lock_guard<std::mutex> lock(mutex());
    auto patch =
        std::make_unique<Patch>(Patch{target, std::move(original), Newest});
    Newest = patch.get();
    return patch;
  }

  /// Removes a patch. The most recent patch of a target is the active one:
  /// `write` puts back what it replaced. Under a more recent patch, the target
  /// is left alone, and that patch puts it back instead.
  /// @param patch The patch.
  /// @param write Called with what to write, for the active patch only.
  template <typename F>
  static void remove(std::unique_ptr<Patch> patch, F &&write) {
    const std::lock_guard<std::mutex> lock(mutex());
    Patch *above = nullptr;
    Patch **link = &Newest;
    for (; *link != patch.get(); link = &(*link)->Older)
      if ((*link)->Target == patch->Target)
        above = *link;
    *link = patch->Older;

    if (above != nullptr)
      above->Original = std::move(patch->Original);
    else
      write(patch->Original);
  }

private:
  static inline Patch *Newest = nullptr;

  static std::mutex &mutex() {
    static std::mutex instance;
    return instance;
  }
};

} // namespace cest::detail

#endif // CEST_MOCKS_PATCH_LIST_HPP

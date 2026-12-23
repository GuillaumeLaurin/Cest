#ifndef CEST_UTILS_TYPE_NAME_HPP
#define CEST_UTILS_TYPE_NAME_HPP

#include <cctype>
#include <string>
#include <string_view>
#include <type_traits>

namespace cest {

namespace detail {

/// `name` without the `class `, `struct ` and `enum ` that MSVC writes
/// before every class type, also inside template arguments.
inline std::string stripTypeKeywords(std::string name) {
  for (const char *keyword : {"class ", "struct ", "enum "}) {
    const std::string k(keyword);
    std::size_t at = 0;
    while ((at = name.find(k, at)) != std::string::npos) {
      const bool wordStart =
          at == 0 || !(std::isalnum(static_cast<unsigned char>(name[at - 1])) ||
                       name[at - 1] == '_');
      if (wordStart)
        name.erase(at, k.size());
      else
        at += k.size();
    }
  }
  return name;
}

/// A readable name for `T`, taken from the compiler's function signature:
/// `int`, `std::string`, `my::Order`.
template <typename T> std::string typeName() {
  if constexpr (std::is_same_v<T, std::string>) {
    return "std::string";
  } else if constexpr (std::is_same_v<T, std::string_view>) {
    return "std::string_view";
  } else {
#if defined(_MSC_VER) && !defined(__clang__)
    std::string_view name = __FUNCSIG__;
    const std::string_view start = "typeName<";
    const std::string_view end = ">(void)";
#else
    std::string_view name = __PRETTY_FUNCTION__;
    const std::string_view start = "T = ";
    const std::string_view end = "]";
#endif
    const auto from = name.find(start);
    if (from == std::string_view::npos)
      return "T";
    name.remove_prefix(from + start.size());
    const auto to = name.rfind(end);
    if (to != std::string_view::npos)
      name = name.substr(0, to);
    // GCC: "int; std::string = ..." when the signature has more parameters.
    const auto semicolon = name.find(';');
    if (semicolon != std::string_view::npos)
      name = name.substr(0, semicolon);
    return stripTypeKeywords(std::string(name));
  }
}

} // namespace detail

/**
 * @brief The name of `T` in typed test names (`it.forTypes`) and in
 *        argument matcher descriptions. Specialise it for a shorter or
 *        more readable name:
 *
 *     template <> struct cest::TypeName<my::Matrix<float, 4>> {
 *       static std::string name() { return "Matrix4f"; }
 *     };
 */
template <typename T> struct TypeName {
  static std::string name() { return detail::typeName<T>(); }
};

} // namespace cest

#endif // CEST_UTILS_TYPE_NAME_HPP

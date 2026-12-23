#ifndef CEST_UTILS_TYPE_NAME_HPP
#define CEST_UTILS_TYPE_NAME_HPP

/**
 * @file cest/utils/type_name.hpp
 * @brief Readable type names, for typed tests and matcher descriptions.
 */

#include <cctype>
#include <string>
#include <string_view>
#include <type_traits>

namespace cest {

/**
 * @namespace cest::detail
 * @brief Implementation details. Not part of the public API: names and
 * signatures may change in any release.
 */
namespace detail {

/**
 * @brief Removes the `class `, `struct ` and `enum ` that MSVC writes before
 * every class type, also inside template arguments.
 * @param name A type name as the compiler spells it.
 * @return `name` without those keywords.
 */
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

/**
 * @brief The name of a fundamental type, the same on every compiler (GCC
 * writes `long int` for `long`).
 * @tparam T Any type.
 * @return The name, or nullptr when `T` is not a fundamental type.
 */
template <typename T> constexpr const char *fundamentalName() {
  if constexpr (std::is_same_v<T, bool>)
    return "bool";
  if constexpr (std::is_same_v<T, char>)
    return "char";
  if constexpr (std::is_same_v<T, signed char>)
    return "signed char";
  if constexpr (std::is_same_v<T, unsigned char>)
    return "unsigned char";
  if constexpr (std::is_same_v<T, wchar_t>)
    return "wchar_t";
  if constexpr (std::is_same_v<T, char8_t>)
    return "char8_t";
  if constexpr (std::is_same_v<T, char16_t>)
    return "char16_t";
  if constexpr (std::is_same_v<T, char32_t>)
    return "char32_t";
  if constexpr (std::is_same_v<T, short>)
    return "short";
  if constexpr (std::is_same_v<T, unsigned short>)
    return "unsigned short";
  if constexpr (std::is_same_v<T, int>)
    return "int";
  if constexpr (std::is_same_v<T, unsigned int>)
    return "unsigned int";
  if constexpr (std::is_same_v<T, long>)
    return "long";
  if constexpr (std::is_same_v<T, unsigned long>)
    return "unsigned long";
  if constexpr (std::is_same_v<T, long long>)
    return "long long";
  if constexpr (std::is_same_v<T, unsigned long long>)
    return "unsigned long long";
  if constexpr (std::is_same_v<T, float>)
    return "float";
  if constexpr (std::is_same_v<T, double>)
    return "double";
  if constexpr (std::is_same_v<T, long double>)
    return "long double";
  return nullptr;
}

/**
 * @brief A readable name for `T`: `int`, `std::string`, `my::Order`.
 *
 * Fundamental types and std::string have fixed names; other types are read
 * from the compiler's function signature (`__PRETTY_FUNCTION__` or
 * `__FUNCSIG__`).
 *
 * @tparam T Any type.
 * @return Its name, or `"T"` when the signature cannot be read.
 */
template <typename T> std::string typeName() {
  if constexpr (fundamentalName<T>() != nullptr) {
    return fundamentalName<T>();
  } else if constexpr (std::is_same_v<T, std::string>) {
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
  /// @brief The name shown for `T`.
  /// @return detail::typeName<T>() unless specialised.
  static std::string name() { return detail::typeName<T>(); }
};

} // namespace cest

#endif // CEST_UTILS_TYPE_NAME_HPP

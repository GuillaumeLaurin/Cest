#ifndef CEST_REPORTERS_GITHUB_REPORTER_HPP
#define CEST_REPORTERS_GITHUB_REPORTER_HPP

#include "cest/cli.hpp"

#include "cest/reporters/record_reporter.hpp"

#include <optional>
#include <ostream>
#include <string>

namespace cest {

namespace reporters {

/**
 * @brief Writes GitHub Actions workflow commands: one `::error` line per
 *        failed or crashed test and per hook error, so that the failures
 *        show up in the pull request diff, at the line of the failing
 *        assertion when it is known.
 *
 * A file under $GITHUB_WORKSPACE is given relative to it, as GitHub
 * expects.
 */
class GitHubReporter : public RecordReporter {
public:
  using RecordReporter::RecordReporter;

  /// The `data` part of a workflow command: `%`, CR and LF escaped.
  static std::string escapeData(const std::string &text) {
    std::string out;
    for (const char c : text) {
      if (c == '%')
        out += "%25";
      else if (c == '\r')
        out += "%0D";
      else if (c == '\n')
        out += "%0A";
      else
        out += c;
    }
    return out;
  }

  /// A property value (`file=`, `title=`): also `:` and `,`.
  static std::string escapeProperty(const std::string &text) {
    std::string out;
    for (const char c : escapeData(text)) {
      if (c == ':')
        out += "%3A";
      else if (c == ',')
        out += "%2C";
      else
        out += c;
    }
    return out;
  }

  /// `file` relative to `workspace` when it is inside it, with `/`.
  static std::string relativeTo(const std::string &file,
                                const std::string &workspace) {
    std::string f = file;
    std::string w = workspace;
    for (auto *s : {&f, &w})
      for (char &c : *s)
        if (c == '\\')
          c = '/';
    while (!w.empty() && w.back() == '/')
      w.pop_back();
    if (!w.empty() && f.size() > w.size() && f.compare(0, w.size(), w) == 0 &&
        f[w.size()] == '/')
      return f.substr(w.size() + 1);
    return f;
  }

  /// Use this workspace instead of $GITHUB_WORKSPACE (used by tests).
  void setWorkspace(std::string workspace) { Workspace = std::move(workspace); }

protected:
  const char *kind() const override { return "github"; }

  void write(std::ostream &os, int, int, int) override {
    const std::string workspace =
        Workspace ? *Workspace
                  : cli::detail::environment("GITHUB_WORKSPACE").value_or("");
    for (const auto &r : records()) {
      if (r.Kind != Status::Failed && r.Kind != Status::Crashed &&
          r.Kind != Status::HookError)
        continue;
      const std::string file = r.Where ? r.Where->File : r.File;
      os << "::error ";
      bool first = true;
      if (!file.empty()) {
        os << "file=" << escapeProperty(relativeTo(file, workspace));
        first = false;
        if (r.Where)
          os << ",line=" << r.Where->Line;
      }
      os << (first ? "" : ",") << "title=" << escapeProperty(r.Path)
         << "::" << escapeData(r.Message) << '\n';
    }
  }

private:
  std::optional<std::string> Workspace;
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_GITHUB_REPORTER_HPP

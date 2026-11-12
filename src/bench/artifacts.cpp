// src/bench/artifacts.cpp — Starter (WP-0, owner A). Implemented infrastructure.
#include "bench/artifacts.hpp"

#include <sys/stat.h>
#include <sys/types.h>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace cpulp::bench {
namespace {

std::vector<std::string> split_components(const std::string& p) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= p.size()) {
    const std::size_t slash = p.find('/', start);
    const std::string part = p.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (!part.empty() && part != ".") {
      if (part == "..") {
        if (!parts.empty()) parts.pop_back();
      } else {
        parts.push_back(part);
      }
    }
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return parts;
}

std::string join_components(const std::vector<std::string>& parts, std::size_t count) {
  std::string out;
  for (std::size_t i = 0; i < count; ++i) out += "/" + parts[i];
  return out.empty() ? "/" : out;
}

}  // namespace

bool canonical_path(const std::string& path, std::string* out) {
  if (path.empty() || path[0] != '/') return false;
  const std::vector<std::string> parts = split_components(path);
  // Find the longest existing prefix and resolve it with realpath().
  for (std::size_t n = parts.size() + 1; n-- > 0;) {
    const std::string prefix = join_components(parts, n);
    char resolved[PATH_MAX];
    if (::realpath(prefix.c_str(), resolved) != nullptr) {
      std::string result(resolved);
      for (std::size_t i = n; i < parts.size(); ++i) {
        if (result != "/") result += "/";
        result += parts[i];
      }
      *out = result;
      return true;
    }
  }
  return false;
}

bool path_is_within(const std::string& child, const std::string& parent) {
  if (parent == "/") return true;
  if (child == parent) return true;
  return child.size() > parent.size() && child.compare(0, parent.size(), parent) == 0 &&
         child[parent.size()] == '/';
}

bool make_dirs(const std::string& path, std::string* error) {
  if (path.empty() || path[0] != '/') {
    if (error != nullptr) *error = "make_dirs needs an absolute path: " + path;
    return false;
  }
  const std::vector<std::string> parts = split_components(path);
  for (std::size_t n = 1; n <= parts.size(); ++n) {
    const std::string p = join_components(parts, n);
    if (::mkdir(p.c_str(), 0755) != 0 && errno != EEXIST) {
      if (error != nullptr) *error = "mkdir " + p + ": " + std::strerror(errno);
      return false;
    }
  }
  return true;
}

bool check_artifacts_root(const std::string& root, const std::string& source_root,
                          std::string* canonical, std::string* error) {
  if (root.empty() || root[0] != '/') {
    if (error != nullptr) *error = "--artifacts-root must be an absolute path (got '" + root + "')";
    return false;
  }
  std::string root_c, src_c;
  if (!canonical_path(root, &root_c) || !canonical_path(source_root, &src_c)) {
    if (error != nullptr) *error = "cannot canonicalize artifacts root or source root";
    return false;
  }
  if (path_is_within(root_c, src_c)) {
    if (error != nullptr) *error = "artifacts root " + root_c + " is inside the source checkout " + src_c;
    return false;
  }
  if (path_is_within(src_c, root_c)) {
    if (error != nullptr) *error = "artifacts root " + root_c + " contains the source checkout " + src_c;
    return false;
  }
  *canonical = root_c;
  return true;
}

bool check_output_path(const std::string& path, const std::string& artifacts_root_canonical,
                       const std::string& source_root, std::string* error) {
  std::string p_c, src_c;
  if (!canonical_path(path, &p_c) || !canonical_path(source_root, &src_c)) {
    if (error != nullptr) *error = "output path must be absolute: " + path;
    return false;
  }
  if (!path_is_within(p_c, artifacts_root_canonical)) {
    if (error != nullptr) *error = "output path " + p_c + " is not inside the artifacts root " + artifacts_root_canonical;
    return false;
  }
  if (path_is_within(p_c, src_c)) {
    if (error != nullptr) *error = "output path " + p_c + " is inside the source checkout";
    return false;
  }
  return true;
}

}  // namespace cpulp::bench

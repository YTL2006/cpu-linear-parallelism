// src/bench/artifacts.hpp — artifacts-root / output-path helpers (07 §5.2, R1.1 N02, errata C1).
// Owner: A (WP-0 Starter). Shared by cpulp_bench and the test harness.
#pragma once

#include <string>

namespace cpulp::bench {

// Absolute, normalized path: realpath() of the longest existing prefix + the remaining
// components ('.'/'..' removed lexically). Returns false for relative input.
bool canonical_path(const std::string& path, std::string* out);

// true if `child` equals `parent` or lies below it (both canonical).
bool path_is_within(const std::string& child, const std::string& parent);

// mkdir -p (mode 0755).
bool make_dirs(const std::string& path, std::string* error);

// Rules for --artifacts-root (and any output directory derived from it):
//  - absolute path;
//  - not inside the source checkout, and not an ancestor of it (so no output can land in
//    the checkout through the root).
// On success *canonical holds the normalized root.
bool check_artifacts_root(const std::string& root, const std::string& source_root,
                          std::string* canonical, std::string* error);

// An output path must be inside the canonical artifacts root and outside the source root.
bool check_output_path(const std::string& path, const std::string& artifacts_root_canonical,
                       const std::string& source_root, std::string* error);

}  // namespace cpulp::bench

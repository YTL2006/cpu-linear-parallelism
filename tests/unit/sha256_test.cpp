// tests/unit/sha256_test.cpp — E0-U-SHA-01 (05 §3.8, R1.1 N05). Owner: A (WP-0 Starter).
// FIPS 180-4 vectors; streaming / block-boundary agreement with Python hashlib; cpulp_bench's own
// /proc/self/exe hash == C++ file hash == Python hashlib == build_info.json binaries; and this
// test executable's hash == build_info.json. Run after both a clean and an incremental build.
#include <cstdint>
#include <string>

#include "bench/json_util.hpp"
#include "bench/sha256.hpp"
#include "test_harness.hpp"

namespace {

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

std::string python_sha256(const std::string& path) {
  std::string out;
  const std::string cmd = cpulp::test::shell_quote(cpulp::test::python()) +
                          " -B -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],\"rb\").read()).hexdigest())' " +
                          cpulp::test::shell_quote(path);
  if (cpulp::test::run_command(cmd, &out) != 0) return "python-error";
  return trim(out);
}

}  // namespace

CPULP_CASE("E0-U-SHA-01") {
  using cpulp::bench::sha256_hex;
  // FIPS 180-4 / NIST example vectors.
  CPULP_CHECK(sha256_hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CPULP_CHECK(sha256_hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  const std::string two_block = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  CPULP_CHECK(sha256_hex(two_block.data(), two_block.size()) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  {
    cpulp::bench::Sha256 h;
    const std::string chunk(1000, 'a');
    for (int i = 0; i < 1000; ++i) h.update(chunk.data(), chunk.size());   // one million 'a'
    CPULP_CHECK(cpulp::bench::to_hex(h.finish()) ==
                "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  }
  // Every length around the 55/56/64-byte padding boundaries, cross-checked with Python.
  const std::string dir = cpulp::test::case_tmp_dir();
  CPULP_CHECK(!dir.empty());
  std::string data;
  std::uint32_t x = 12345;
  for (int i = 0; i < 300; ++i) {
    x = x * 1103515245u + 12345u;
    data.push_back(static_cast<char>(x >> 24));
  }
  int mismatches = 0;
  for (std::size_t len : {0u, 1u, 55u, 56u, 57u, 63u, 64u, 65u, 119u, 120u, 127u, 128u, 129u, 300u}) {
    const std::string path = dir + "/len" + std::to_string(len) + ".bin";
    cpulp::test::write_file(path, data.substr(0, len));
    std::string file_hex, err;
    const bool ok = cpulp::bench::sha256_file_hex(path, &file_hex, &err);
    if (!ok || file_hex != python_sha256(path) || file_hex != sha256_hex(data.data(), len)) ++mismatches;
  }
  CPULP_CHECK(mismatches == 0);

  // cpulp_bench: self hash of /proc/self/exe == file hash == Python == build_info.json.
  const std::string build = cpulp::test::build_dir();
  CPULP_CHECK(!build.empty());
  const std::string bench = build + "/bin/cpulp_bench";
  std::string self_hex;
  CPULP_CHECK(cpulp::test::run_command(cpulp::test::shell_quote(bench) + " --print-self-sha256", &self_hex) == 0);
  self_hex = trim(self_hex);
  std::string file_hex, err;
  CPULP_CHECK(cpulp::bench::sha256_file_hex(bench, &file_hex, &err));
  CPULP_CHECK(self_hex.size() == 64 && self_hex == file_hex);
  CPULP_CHECK(file_hex == python_sha256(bench));
  std::string text;
  cpulp::bench::JsonValue bi;
  CPULP_CHECK(cpulp::bench::read_text_file(build + "/build_info.json", &text, &err) &&
              cpulp::bench::parse_json(text, &bi, &err));
  const cpulp::bench::JsonValue* bins = bi.get("binaries");
  CPULP_CHECK(bins != nullptr);
  if (bins != nullptr) {
    const cpulp::bench::JsonValue* b = bins->get("cpulp_bench");
    CPULP_CHECK(b != nullptr && b->text == file_hex);
    // This test executable's own hash matches build_info too.
    std::string mine;
    CPULP_CHECK(cpulp::bench::sha256_file_hex("/proc/self/exe", &mine, &err));
    const cpulp::bench::JsonValue* t = bins->get("tests/sha256_test");
    CPULP_CHECK(t != nullptr && t->text == mine);
  }
  cpulp::test::note("cpulp_bench sha256 " + file_hex);
}

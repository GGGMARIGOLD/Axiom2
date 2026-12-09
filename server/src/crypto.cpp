#include "crypto.hpp"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <stdexcept>
#include <vector>

namespace axiom::crypto {

namespace {
constexpr int kLogN = 15;  // N = 32768
constexpr int kR = 8;
constexpr int kP = 1;
constexpr std::size_t kKeyLen = 32;
constexpr std::size_t kSaltLen = 16;
constexpr uint64_t kMaxMem = 64ull * 1024 * 1024;

const char* kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == sep) { out.push_back(cur); cur.clear(); }
    else cur += c;
  }
  out.push_back(cur);
  return out;
}

bool scrypt(const std::string& pw, const std::string& salt, int logN, int r, int p,
            std::string& out) {
  out.assign(kKeyLen, '\0');
  return EVP_PBE_scrypt(pw.data(), pw.size(),
                        reinterpret_cast<const unsigned char*>(salt.data()), salt.size(),
                        uint64_t(1) << logN, r, p, kMaxMem,
                        reinterpret_cast<unsigned char*>(out.data()), out.size()) == 1;
}
}  // namespace

std::string random_bytes(std::size_t n) {
  std::string s(n, '\0');
  if (RAND_bytes(reinterpret_cast<unsigned char*>(s.data()), static_cast<int>(n)) != 1)
    throw std::runtime_error("RAND_bytes failed");
  return s;
}

std::string b64url(const std::string& raw) {
  std::string out;
  unsigned val = 0;
  int bits = -6;
  for (unsigned char c : raw) {
    val = (val << 8) + c;
    bits += 8;
    while (bits >= 0) {
      out.push_back(kAlphabet[(val >> bits) & 0x3F]);
      bits -= 6;
    }
  }
  if (bits > -6) out.push_back(kAlphabet[((val << 8) >> (bits + 8)) & 0x3F]);
  return out;
}

bool b64url_decode(const std::string& in, std::string& out) {
  int map[256];
  for (int& m : map) m = -1;
  for (int i = 0; i < 64; i++) map[static_cast<unsigned char>(kAlphabet[i])] = i;
  out.clear();
  unsigned val = 0;
  int bits = -8;
  for (unsigned char c : in) {
    if (map[c] < 0) return false;
    val = (val << 6) + map[c];
    bits += 6;
    if (bits >= 0) {
      out.push_back(static_cast<char>((val >> bits) & 0xFF));
      bits -= 8;
    }
  }
  return true;
}

std::string random_token(std::size_t n) { return b64url(random_bytes(n)); }

std::string sha256_hex(const std::string& data) {
  unsigned char md[EVP_MAX_MD_SIZE];
  unsigned int len = 0;
  if (EVP_Digest(data.data(), data.size(), md, &len, EVP_sha256(), nullptr) != 1)
    throw std::runtime_error("sha256 failed");
  static const char* hex = "0123456789abcdef";
  std::string out;
  for (unsigned i = 0; i < len; i++) {
    out.push_back(hex[md[i] >> 4]);
    out.push_back(hex[md[i] & 15]);
  }
  return out;
}

bool ct_equal(const std::string& a, const std::string& b) {
  if (a.size() != b.size() || a.empty()) return false;
  return CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

std::string hash_password(const std::string& password) {
  std::string salt = random_bytes(kSaltLen), key;
  if (!scrypt(password, salt, kLogN, kR, kP, key)) throw std::runtime_error("scrypt failed");
  return "scrypt$" + std::to_string(kLogN) + "$" + std::to_string(kR) + "$" +
         std::to_string(kP) + "$" + b64url(salt) + "$" + b64url(key);
}

bool verify_password(const std::string& password, const std::string& stored) {
  auto parts = split(stored, '$');
  if (parts.size() != 6 || parts[0] != "scrypt") return false;
  int logN, r, p;
  try {
    logN = std::stoi(parts[1]);
    r = std::stoi(parts[2]);
    p = std::stoi(parts[3]);
  } catch (...) {
    return false;
  }
  if (logN < 10 || logN > 20 || r < 1 || r > 32 || p < 1 || p > 8) return false;
  std::string salt, expected, actual;
  if (!b64url_decode(parts[4], salt) || !b64url_decode(parts[5], expected)) return false;
  if (!scrypt(password, salt, logN, r, p, actual)) return false;
  return ct_equal(actual, expected);
}

}  // namespace axiom::crypto

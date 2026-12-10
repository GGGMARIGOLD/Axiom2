// Cryptographic helpers: secure randomness, hashing, password storage.
#pragma once
#include <cstdint>
#include <string>

namespace axiom::crypto {

// Cryptographically secure random bytes from OpenSSL's CSPRNG.
std::string random_bytes(std::size_t n);

// URL-safe base64 without padding.
std::string b64url(const std::string& raw);
bool b64url_decode(const std::string& in, std::string& out);

// Random URL-safe token carrying n bytes of entropy.
std::string random_token(std::size_t n = 32);

// Hex SHA-256 digest (used to store session tokens, never the raw token).
std::string sha256_hex(const std::string& data);

// Constant-time comparison.
bool ct_equal(const std::string& a, const std::string& b);

// Password hashing with scrypt (memory-hard). Format:
//   scrypt$<log2 N>$<r>$<p>$<salt b64url>$<hash b64url>
std::string hash_password(const std::string& password);
bool verify_password(const std::string& password, const std::string& stored);

// Base32 (RFC 4648, no padding), as used by authenticator apps.
std::string base32(const std::string& raw);
bool base32_decode(const std::string& in, std::string& out);

// Time-based one-time password (RFC 6238: HMAC-SHA1, 30 s steps, 6 digits) for a given step.
std::string totp(const std::string& secret_raw, int64_t step);

}  // namespace axiom::crypto

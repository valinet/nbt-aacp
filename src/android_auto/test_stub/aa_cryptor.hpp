// Stand-in for aa_cryptor.hpp in test_session_car_host.cpp: the handshake is one message, nothing is encrypted.
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef AA_CRYPTOR_HPP
#define AA_CRYPTOR_HPP
#include <stddef.h>
#include <stdint.h>
#include <vector>
namespace nbt {
class AACryptor {
    bool done_;
public:
    AACryptor() : done_(false) {}
    bool init() { return true; }
    void cleanup() { done_ = false; }
    bool startHandshake(std::vector<uint8_t>& o) { o.assign(4, 1); return true; }
    bool processHandshakeData(const uint8_t*, size_t, std::vector<uint8_t>& o) { o.clear(); done_ = true; return true; }
    bool isHandshakeComplete() const { return done_; }
    bool encrypt(const uint8_t* d, size_t n, std::vector<uint8_t>& o) { o.assign(d, d + n); return n <= 16384; }
    bool decrypt(const uint8_t* d, size_t n, std::vector<uint8_t>& o) { o.assign(d, d + n); return true; }
    const char* lastError() const { return ""; }
    size_t pendingOut() const { return 0; }
};
}
#endif

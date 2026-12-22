#pragma once
#include "document.hpp"
#ifdef __OBJC__
#import <Foundation/Foundation.h>
#else
#include <openssl/evp.h>
#endif
#include <limits>
#include <vector>

namespace goo_plan {
// Both the workspace and plain Foil stages load the same exported Silo envelope.
// Enki checks the decoded payload against the declared root before running it.
inline void open_bundle(PinSession *vm, const Json &pin, bool workspace = false) {
    const auto &root = pin.at("root").get_ref<const string &>();
    const auto &bundle = pin.at("bundle").get_ref<const string &>();
    require(pin.at("format") == "enki-silo-bundle-v1" && root.size() == 64 &&
                root.find_first_not_of("0123456789abcdef") == string::npos &&
                !bundle.empty() && bundle.size() % 4 == 0 && bundle.size() <= std::numeric_limits<int>::max(),
            "Invalid Foil bundle");
    unsigned char hash[32];
    for (unsigned i = 0; i < 32; ++i)
        hash[i] = std::stoul(root.substr(i * 2, 2), nullptr, 16);
    auto open = workspace ? goo_workspace_open : goo_open;
#ifdef __OBJC__
    NSData *encoded = [NSData dataWithBytes:bundle.data() length:bundle.size()];
    NSData *decoded = [[NSData alloc] initWithBase64EncodedData:encoded options:0];
    require(decoded.length > 0, "Invalid host bundle");
    int status = open(vm, static_cast<const unsigned char *>(decoded.bytes), decoded.length, hash);
#else
    std::vector<unsigned char> bytes(bundle.size() / 4 * 3);
    int n = EVP_DecodeBlock(bytes.data(), reinterpret_cast<const unsigned char *>(bundle.data()), bundle.size());
    require(n > 0, "Invalid host bundle");
    for (auto i = bundle.rbegin(); i != bundle.rend() && *i == '='; ++i)
        --n;
    require(n > 0, "Invalid host bundle");
    int status = open(vm, bytes.data(), n, hash);
#endif
    if (status)
        throw std::runtime_error(string("Cannot load Goo host pin: ") + goo_error(vm));
}
} // namespace goo_plan

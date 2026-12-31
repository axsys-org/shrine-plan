#ifndef IOS_SHIM_OPENSSL_SHA_H
#define IOS_SHIM_OPENSSL_SHA_H

#include <CommonCrypto/CommonDigest.h>
#include <stddef.h>
#include <stdint.h>

static inline unsigned char* SHA256(const unsigned char* d, size_t n,
                                    unsigned char* md) {
  static unsigned char buf[CC_SHA256_DIGEST_LENGTH];
  unsigned char* out = md ? md : buf;
  CC_SHA256(d, (CC_LONG)n, out);
  return out;
}

#endif

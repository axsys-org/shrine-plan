#ifndef IOS_SHIM_OPENSSL_EVP_H
#define IOS_SHIM_OPENSSL_EVP_H

#include <CommonCrypto/CommonDigest.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  CC_SHA256_CTX ctx;
  int initialized;
} EVP_MD_CTX;

typedef struct {
  int dummy;
} EVP_MD;

static inline const EVP_MD* EVP_sha256(void) {
  static const EVP_MD m = {1};
  return &m;
}

static inline EVP_MD_CTX* EVP_MD_CTX_new(void) {
  EVP_MD_CTX* c = (EVP_MD_CTX*)calloc(1, sizeof(EVP_MD_CTX));
  return c;
}

static inline void EVP_MD_CTX_free(EVP_MD_CTX* c) {
  free(c);
}

static inline int EVP_DigestInit_ex(EVP_MD_CTX* c, const EVP_MD* type,
                                    void* impl) {
  (void)type;
  (void)impl;
  if (!c) return 0;
  CC_SHA256_Init(&c->ctx);
  c->initialized = 1;
  return 1;
}

static inline int EVP_DigestUpdate(EVP_MD_CTX* c, const void* d, size_t cnt) {
  if (!c) return 0;
  CC_SHA256_Update(&c->ctx, d, (CC_LONG)cnt);
  return 1;
}

static inline int EVP_DigestFinal_ex(EVP_MD_CTX* c, unsigned char* md,
                                     unsigned int* s) {
  if (!c) return 0;
  CC_SHA256_Final(md, &c->ctx);
  if (s) *s = CC_SHA256_DIGEST_LENGTH;
  return 1;
}

#endif

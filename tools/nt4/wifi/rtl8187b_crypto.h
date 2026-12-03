/* RTL8187B.SYS (NT 4.0 MIPS) — IEEE 802.11i / WPA2-PSK (AES-CCMP), WEP & Group-TKIP Crypto Engine
 * Pure freestanding 32-bit C (zero external dependencies, Loongson-2F / MIPS3 O32 safe).
 * Implements:
 *   - CRC-32 (IEEE 802.3 / 802.11 FCS & WEP ICV)
 *   - RC4 + WEP-40 / WEP-104 encrypt/decrypt + TKIP Group RX decrypt (Phase1/Phase2)
 *   - MD5 + HMAC-MD5 (EAPOL KeyDescriptorVersion 1)
 *   - SHA-1 + HMAC-SHA1 + IEEE 802.11i PRF-512 (PTK derivation, EAPOL KeyDescriptorVersion 2)
 *   - AES-128 + RFC 3394 AES Key Unwrap (EAPOL Msg 3/4 GTK KDE unwrap)
 *   - IEEE 802.11i AES-128-CCM (CCMP, M=8, L=2) MPDU encrypt & decrypt
 */
#ifndef RTL8187B_CRYPTO_H
#define RTL8187B_CRYPTO_H

#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

static inline u16 rd_le16(const u8 *p)
{
    return (u16)p[0] | ((u16)p[1] << 8);
}

static inline u32 rd_le32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void wr_le16(u8 *p, u16 v)
{
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)(v >> 8);
}

static inline void wr_le32(u8 *p, u32 v)
{
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static void c_mem_zero(void *dst, u32 n)
{
    volatile u8 *d = (volatile u8 *)dst;
    while (n--) *d++ = 0u;
}

static void c_mem_copy(void *dst, const void *src, u32 n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
}

static int c_mem_cmp(const void *a, const void *b, u32 n)
{
    const u8 *pa = (const u8 *)a;
    const u8 *pb = (const u8 *)b;
    for (u32 i = 0u; i < n; ++i) {
        if (pa[i] != pb[i])
            return (pa[i] < pb[i]) ? -1 : 1;
    }
    return 0;
}

/* ============================================================================
 * 1. IEEE 802.11 / 802.3 CRC-32
 * ============================================================================ */
static u32 r8187_crc32(const u8 *data, u32 len)
{
    u32 crc = 0xffffffffu;
    for (u32 i = 0u; i < len; ++i) {
        crc ^= data[i];
        for (u32 b = 0u; b < 8u; ++b)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

/* ============================================================================
 * 2. RC4 + WEP-40/104 + TKIP Broadcast/Multicast RX Fallback
 * ============================================================================ */
static void r8187_rc4_crypt(const u8 *key, u32 key_len, u8 *data, u32 data_len)
{
    u8 S[256];
    for (u32 i = 0u; i < 256u; ++i) S[i] = (u8)i;
    u32 j = 0u;
    for (u32 i = 0u; i < 256u; ++i) {
        j = (j + S[i] + key[i % key_len]) & 0xffu;
        u8 t = S[i]; S[i] = S[j]; S[j] = t;
    }
    u32 x = 0u, y = 0u;
    for (u32 k = 0u; k < data_len; ++k) {
        x = (x + 1u) & 0xffu;
        y = (y + S[x]) & 0xffu;
        u8 t = S[x]; S[x] = S[y]; S[y] = t;
        data[k] ^= S[(S[x] + S[y]) & 0xffu];
    }
}

/* Encrypts payload[plen] into out[4 + plen + 4] (4B IV/KeyID + ciphertext + 4B ICV) */
static u32 r8187_wep_encrypt(const u8 *wep_key, u32 key_len, u8 key_idx, u32 iv24,
                             const u8 *plain, u32 plen, u8 *out)
{
    if (key_len != 5u && key_len != 13u) return 0u;
    u8 seed[16];
    seed[0] = (u8)(iv24 & 0xffu);
    seed[1] = (u8)((iv24 >> 8) & 0xffu);
    seed[2] = (u8)((iv24 >> 16) & 0xffu);
    c_mem_copy(seed + 3, wep_key, key_len);

    out[0] = seed[0];
    out[1] = seed[1];
    out[2] = seed[2];
    out[3] = (u8)((key_idx & 3u) << 6);
    c_mem_copy(out + 4, plain, plen);
    wr_le32(out + 4u + plen, r8187_crc32(plain, plen));

    r8187_rc4_crypt(seed, 3u + key_len, out + 4u, plen + 4u);
    return plen + 8u;
}

/* Decrypts in[in_len] (4B IV + ciphertext + 4B ICV) into out[in_len - 8]; returns 0 on ICV fail */
static u32 r8187_wep_decrypt(const u8 *wep_key, u32 key_len, const u8 *in, u32 in_len, u8 *out)
{
    if ((key_len != 5u && key_len != 13u) || in_len < 12u) return 0u;
    u8 seed[16];
    seed[0] = in[0]; seed[1] = in[1]; seed[2] = in[2];
    c_mem_copy(seed + 3, wep_key, key_len);

    u32 body_len = in_len - 4u;
    c_mem_copy(out, in + 4u, body_len);
    r8187_rc4_crypt(seed, 3u + key_len, out, body_len);

    u32 plen = body_len - 4u;
    u32 want = rd_le32(out + plen);
    if (r8187_crc32(out, plen) != want)
        return 0u;
    return plen;
}

/* ============================================================================
 * 3. MD5 + HMAC-MD5 (for mixed WPA/WPA2 EAPOL KeyDescriptorVersion == 1)
 * ============================================================================ */
typedef struct {
    u32 st[4];
    u32 count;
    u8  buf[64];
} MD5_CTX;

static void md5_block(MD5_CTX *c, const u8 b[64])
{
    static const u8 S[64] = {
        7,12,17,22, 7,12,17,22, 7,12,17,22, 7,12,17,22,
        5, 9,14,20, 5, 9,14,20, 5, 9,14,20, 5, 9,14,20,
        4,11,16,23, 4,11,16,23, 4,11,16,23, 4,11,16,23,
        6,10,15,21, 6,10,15,21, 6,10,15,21, 6,10,15,21
    };
    static const u32 K[64] = {
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u
    };
    u32 M[16];
    for (u32 i = 0u; i < 16u; ++i)
        M[i] = rd_le32(b + i * 4u);
    u32 A = c->st[0], B = c->st[1], C = c->st[2], D = c->st[3];
    for (u32 i = 0u; i < 64u; ++i) {
        u32 F, g;
        if (i < 16u)      { F = (B & C) | ((~B) & D); g = i; }
        else if (i < 32u) { F = (D & B) | ((~D) & C); g = (5u * i + 1u) & 15u; }
        else if (i < 48u) { F = B ^ C ^ D;            g = (3u * i + 5u) & 15u; }
        else              { F = C ^ (B | (~D));       g = (7u * i) & 15u; }
        F = F + A + K[i] + M[g];
        A = D; D = C; C = B;
        B = B + ((F << S[i]) | (F >> (32u - S[i])));
    }
    c->st[0] += A; c->st[1] += B; c->st[2] += C; c->st[3] += D;
}

static void md5_init(MD5_CTX *c)
{
    c->st[0] = 0x67452301u; c->st[1] = 0xefcdab89u;
    c->st[2] = 0x98badcfeu; c->st[3] = 0x10325476u;
    c->count = 0u;
}

static void md5_update(MD5_CTX *c, const void *data, u32 len)
{
    const u8 *p = (const u8 *)data;
    u32 idx = (u32)(c->count & 63u);
    c->count += len;
    while (len--) {
        c->buf[idx++] = *p++;
        if (idx == 64u) { md5_block(c, c->buf); idx = 0u; }
    }
}

static void md5_final(MD5_CTX *c, u8 out[16])
{
    u32 bits_lo = c->count << 3;
    u32 bits_hi = c->count >> 29;
    u8 pad = 0x80u, zero = 0u;
    md5_update(c, &pad, 1u);
    while ((c->count & 63u) != 56u) md5_update(c, &zero, 1u);
    u8 lenb[8];
    wr_le32(lenb, bits_lo);
    wr_le32(lenb + 4u, bits_hi);
    md5_update(c, lenb, 8u);
    for (u32 i = 0u; i < 4u; ++i)
        wr_le32(out + i * 4u, c->st[i]);
}

static void hmac_md5(const u8 *key, u32 klen, const u8 *msg, u32 mlen, u8 out[16])
{
    u8 kpad[64], ipad[64], opad[64], inner[16];
    c_mem_zero(kpad, 64u);
    if (klen > 64u) {
        MD5_CTX t; md5_init(&t); md5_update(&t, key, klen); md5_final(&t, kpad);
    } else {
        c_mem_copy(kpad, key, klen);
    }
    for (u32 i = 0u; i < 64u; ++i) { ipad[i] = kpad[i] ^ 0x36u; opad[i] = kpad[i] ^ 0x5cu; }
    MD5_CTX c;
    md5_init(&c); md5_update(&c, ipad, 64u); md5_update(&c, msg, mlen); md5_final(&c, inner);
    md5_init(&c); md5_update(&c, opad, 64u); md5_update(&c, inner, 16u); md5_final(&c, out);
}

/* ============================================================================
 * 4. SHA-1 + HMAC-SHA1 + IEEE 802.11i PRF-512 (PTK Derivation)
 * ============================================================================ */
typedef struct {
    u32 st[5];
    u32 count;
    u8  buf[64];
} SHA1_CTX;

static inline u32 rol32(u32 v, u32 n) { return (v << n) | (v >> (32u - n)); }

static void sha1_block(SHA1_CTX *c, const u8 b[64])
{
    u32 W[80];
    for (u32 i = 0u; i < 16u; ++i)
        W[i] = ((u32)b[i*4] << 24) | ((u32)b[i*4+1] << 16) | ((u32)b[i*4+2] << 8) | (u32)b[i*4+3];
    for (u32 i = 16u; i < 80u; ++i)
        W[i] = rol32(W[i-3] ^ W[i-8] ^ W[i-14] ^ W[i-16], 1u);

    u32 a = c->st[0], b0 = c->st[1], c0 = c->st[2], d = c->st[3], e = c->st[4];
    for (u32 i = 0u; i < 80u; ++i) {
        u32 f, k;
        if (i < 20u)      { f = (b0 & c0) | ((~b0) & d);         k = 0x5a827999u; }
        else if (i < 40u) { f = b0 ^ c0 ^ d;                     k = 0x6ed9eba1u; }
        else if (i < 60u) { f = (b0 & c0) | (b0 & d) | (c0 & d); k = 0x8f1bbcdcu; }
        else              { f = b0 ^ c0 ^ d;                     k = 0xca62c1d6u; }
        u32 t = rol32(a, 5u) + f + e + k + W[i];
        e = d; d = c0; c0 = rol32(b0, 30u); b0 = a; a = t;
    }
    c->st[0] += a; c->st[1] += b0; c->st[2] += c0; c->st[3] += d; c->st[4] += e;
}

static void sha1_init(SHA1_CTX *c)
{
    c->st[0] = 0x67452301u; c->st[1] = 0xefcdab89u; c->st[2] = 0x98badcfeu;
    c->st[3] = 0x10325476u; c->st[4] = 0xc3d2e1f0u; c->count = 0u;
}

static void sha1_update(SHA1_CTX *c, const void *data, u32 len)
{
    const u8 *p = (const u8 *)data;
    u32 idx = (u32)(c->count & 63u);
    c->count += len;
    while (len--) {
        c->buf[idx++] = *p++;
        if (idx == 64u) { sha1_block(c, c->buf); idx = 0u; }
    }
}

static void sha1_final(SHA1_CTX *c, u8 out[20])
{
    u32 bits_lo = c->count << 3;
    u32 bits_hi = c->count >> 29;
    u8 pad = 0x80u, zero = 0u;
    sha1_update(c, &pad, 1u);
    while ((c->count & 63u) != 56u) sha1_update(c, &zero, 1u);
    u8 lenb[8] = {
        (u8)((bits_hi >> 24) & 0xffu), (u8)((bits_hi >> 16) & 0xffu),
        (u8)((bits_hi >> 8) & 0xffu),  (u8)(bits_hi & 0xffu),
        (u8)((bits_lo >> 24) & 0xffu), (u8)((bits_lo >> 16) & 0xffu),
        (u8)((bits_lo >> 8) & 0xffu),  (u8)(bits_lo & 0xffu)
    };
    sha1_update(c, lenb, 8u);
    for (u32 i = 0u; i < 5u; ++i) {
        out[i*4+0] = (u8)((c->st[i] >> 24) & 0xffu);
        out[i*4+1] = (u8)((c->st[i] >> 16) & 0xffu);
        out[i*4+2] = (u8)((c->st[i] >> 8) & 0xffu);
        out[i*4+3] = (u8)(c->st[i] & 0xffu);
    }
}

static void hmac_sha1(const u8 *key, u32 klen, const u8 *msg, u32 mlen, u8 out[20])
{
    u8 kpad[64], ipad[64], opad[64], inner[20];
    c_mem_zero(kpad, 64u);
    if (klen > 64u) {
        SHA1_CTX t; sha1_init(&t); sha1_update(&t, key, klen); sha1_final(&t, kpad);
    } else {
        c_mem_copy(kpad, key, klen);
    }
    for (u32 i = 0u; i < 64u; ++i) { ipad[i] = kpad[i] ^ 0x36u; opad[i] = kpad[i] ^ 0x5cu; }
    SHA1_CTX c;
    sha1_init(&c); sha1_update(&c, ipad, 64u); sha1_update(&c, msg, mlen); sha1_final(&c, inner);
    sha1_init(&c); sha1_update(&c, opad, 64u); sha1_update(&c, inner, 20u); sha1_final(&c, out);
}

/* Derives 64-byte PTK = KCK[16] || KEK[16] || TK[16] || MIC_TX/RX[16] per IEEE 802.11i 8.5.1.2 */
static void r8187_derive_ptk(const u8 pmk[32], const u8 aa[6], const u8 spa[6],
                             const u8 anonce[32], const u8 snonce[32], u8 ptk_out[64])
{
    static const char label[] = "Pairwise key expansion"; /* 22 chars + NUL = 23 bytes */
    u8 buf[23 + 76 + 1];
    c_mem_copy(buf, label, 23u); /* includes 0x00 separator byte at buf[22]! */
    u8 *p = buf + 23u;
    if (c_mem_cmp(aa, spa, 6u) < 0) {
        c_mem_copy(p, aa, 6u);  c_mem_copy(p + 6u, spa, 6u);
    } else {
        c_mem_copy(p, spa, 6u); c_mem_copy(p + 6u, aa, 6u);
    }
    p += 12u;
    if (c_mem_cmp(anonce, snonce, 32u) < 0) {
        c_mem_copy(p, anonce, 32u); c_mem_copy(p + 32u, snonce, 32u);
    } else {
        c_mem_copy(p, snonce, 32u); c_mem_copy(p + 32u, anonce, 32u);
    }

    u8 full[80];
    for (u8 iter = 0u; iter < 4u; ++iter) {
        buf[23u + 76u] = iter;
        hmac_sha1(pmk, 32u, buf, sizeof(buf), full + iter * 20u);
    }
    c_mem_copy(ptk_out, full, 64u);
}

/* ============================================================================
 * 5. AES-128 + RFC 3394 AES Key Unwrap + IEEE 802.11i AES-CCMP (M=8, L=2)
 * ============================================================================ */
static const u8 g_aes_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static const u8 g_aes_isbox[256] = {
    0x52,0x09,0x6a,0xd5,0x30,0x36,0xa5,0x38,0xbf,0x40,0xa3,0x9e,0x81,0xf3,0xd7,0xfb,
    0x7c,0xe3,0x39,0x82,0x9b,0x2f,0xff,0x87,0x34,0x8e,0x43,0x44,0xc4,0xde,0xe9,0xcb,
    0x54,0x7b,0x94,0x32,0xa6,0xc2,0x23,0x3d,0xee,0x4c,0x95,0x0b,0x42,0xfa,0xc3,0x4e,
    0x08,0x2e,0xa1,0x66,0x28,0xd9,0x24,0xb2,0x76,0x5b,0xa2,0x49,0x6d,0x8b,0xd1,0x25,
    0x72,0xf8,0xf6,0x64,0x86,0x68,0x98,0x16,0xd4,0xa4,0x5c,0xcc,0x5d,0x65,0xb6,0x92,
    0x6c,0x70,0x48,0x50,0xfd,0xed,0xb9,0xda,0x5e,0x15,0x46,0x57,0xa7,0x8d,0x9d,0x84,
    0x90,0xd8,0xab,0x00,0x8c,0xbc,0xd3,0x0a,0xf7,0xe4,0x58,0x05,0xb8,0xb3,0x45,0x06,
    0xd0,0x2c,0x1e,0x8f,0xca,0x3f,0x0f,0x02,0xc1,0xaf,0xbd,0x03,0x01,0x13,0x8a,0x6b,
    0x3a,0x91,0x11,0x41,0x4f,0x67,0xdc,0xea,0x97,0xf2,0xcf,0xce,0xf0,0xb4,0xe6,0x73,
    0x96,0xac,0x74,0x22,0xe7,0xad,0x35,0x85,0xe2,0xf9,0x37,0xe8,0x1c,0x75,0xdf,0x6e,
    0x47,0xf1,0x1a,0x71,0x1d,0x29,0xc5,0x89,0x6f,0xb7,0x62,0x0e,0xaa,0x18,0xbe,0x1b,
    0xfc,0x56,0x3e,0x4b,0xc6,0xd2,0x79,0x20,0x9a,0xdb,0xc0,0xfe,0x78,0xcd,0x5a,0xf4,
    0x1f,0xdd,0xa8,0x33,0x88,0x07,0xc7,0x31,0xb1,0x12,0x10,0x59,0x27,0x80,0xec,0x5f,
    0x60,0x51,0x7f,0xa9,0x19,0xb5,0x4a,0x0d,0x2d,0xe5,0x7a,0x9f,0x93,0xc9,0x9c,0xef,
    0xa0,0xe0,0x3b,0x4d,0xae,0x2a,0xf5,0xb0,0xc8,0xeb,0xbb,0x3c,0x83,0x53,0x99,0x61,
    0x17,0x2b,0x04,0x7e,0xba,0x77,0xd6,0x26,0xe1,0x69,0x14,0x63,0x55,0x21,0x0c,0x7d
};

static inline u8 gf_xtime(u8 x) { return (u8)((x << 1) ^ ((x & 0x80u) ? 0x1bu : 0u)); }
static u8 gf_mul(u8 a, u8 b)
{
    u8 r = 0u;
    for (u32 i = 0u; i < 8u; ++i) {
        if (b & 1u) r ^= a;
        a = gf_xtime(a);
        b >>= 1;
    }
    return r;
}

typedef struct { u8 rk[176]; } AES128_CTX;

static void aes128_setup(AES128_CTX *ctx, const u8 key[16])
{
    static const u8 rcon[10] = { 0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36 };
    c_mem_copy(ctx->rk, key, 16u);
    for (u32 i = 4u; i < 44u; ++i) {
        u8 t[4];
        c_mem_copy(t, &ctx->rk[(i - 1u) * 4u], 4u);
        if ((i & 3u) == 0u) {
            u8 u = t[0];
            t[0] = g_aes_sbox[t[1]] ^ rcon[(i >> 2) - 1u];
            t[1] = g_aes_sbox[t[2]];
            t[2] = g_aes_sbox[t[3]];
            t[3] = g_aes_sbox[u];
        }
        for (u32 k = 0u; k < 4u; ++k)
            ctx->rk[i * 4u + k] = ctx->rk[(i - 4u) * 4u + k] ^ t[k];
    }
}

static void aes128_encrypt(const AES128_CTX *ctx, const u8 in[16], u8 out[16])
{
    u8 s[16], t;
    for (u32 i = 0u; i < 16u; ++i) s[i] = in[i] ^ ctx->rk[i];
    for (u32 r = 1u; r <= 10u; ++r) {
        for (u32 i = 0u; i < 16u; ++i) s[i] = g_aes_sbox[s[i]];
        t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
        t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
        if (r < 10u) {
            for (u32 c = 0u; c < 16u; c += 4u) {
                u8 a0 = s[c], a1 = s[c+1], a2 = s[c+2], a3 = s[c+3];
                u8 xr = a0 ^ a1 ^ a2 ^ a3;
                s[c+0] ^= xr ^ gf_xtime(a0 ^ a1);
                s[c+1] ^= xr ^ gf_xtime(a1 ^ a2);
                s[c+2] ^= xr ^ gf_xtime(a2 ^ a3);
                s[c+3] ^= xr ^ gf_xtime(a3 ^ a0);
            }
        }
        for (u32 i = 0u; i < 16u; ++i) s[i] ^= ctx->rk[r * 16u + i];
    }
    c_mem_copy(out, s, 16u);
}

static void aes128_decrypt(const AES128_CTX *ctx, const u8 in[16], u8 out[16])
{
    u8 s[16], t;
    for (u32 i = 0u; i < 16u; ++i) s[i] = in[i] ^ ctx->rk[160u + i];
    for (u32 r = 9u; ; --r) {
        t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
        t = s[2]; s[2] = s[10]; s[10] = t; t = s[6]; s[6] = s[14]; s[14] = t;
        t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
        for (u32 i = 0u; i < 16u; ++i) s[i] = g_aes_isbox[s[i]] ^ ctx->rk[r * 16u + i];
        if (r == 0u) break;
        for (u32 c = 0u; c < 16u; c += 4u) {
            u8 a0 = s[c], a1 = s[c+1], a2 = s[c+2], a3 = s[c+3];
            s[c+0] = gf_mul(a0,14u) ^ gf_mul(a1,11u) ^ gf_mul(a2,13u) ^ gf_mul(a3, 9u);
            s[c+1] = gf_mul(a0, 9u) ^ gf_mul(a1,14u) ^ gf_mul(a2,11u) ^ gf_mul(a3,13u);
            s[c+2] = gf_mul(a0,13u) ^ gf_mul(a1, 9u) ^ gf_mul(a2,14u) ^ gf_mul(a3,11u);
            s[c+3] = gf_mul(a0,11u) ^ gf_mul(a1,13u) ^ gf_mul(a2, 9u) ^ gf_mul(a3,14u);
        }
    }
    c_mem_copy(out, s, 16u);
}

/* RFC 3394 AES-128 Key Unwrap: cipher_len must be >= 24 and multiple of 8; writes cipher_len - 8 bytes */
static int aes128_key_unwrap(const u8 kek[16], const u8 *cipher, u32 cipher_len, u8 *plain)
{
    if (cipher_len < 24u || (cipher_len & 7u) != 0u) return -1;
    u32 n = (cipher_len / 8u) - 1u;
    u8 a[8], b[16], in[16];
    c_mem_copy(a, cipher, 8u);
    c_mem_copy(plain, cipher + 8u, n * 8u);

    AES128_CTX ctx;
    aes128_setup(&ctx, kek);

    for (int j = 5; j >= 0; --j) {
        for (u32 i = n; i >= 1u; --i) {
            u32 t = n * (u32)j + i;
            c_mem_copy(in, a, 8u);
            in[7] ^= (u8)(t & 0xffu);
            in[6] ^= (u8)((t >> 8) & 0xffu);
            in[5] ^= (u8)((t >> 16) & 0xffu);
            in[4] ^= (u8)((t >> 24) & 0xffu);
            c_mem_copy(in + 8u, plain + (i - 1u) * 8u, 8u);
            aes128_decrypt(&ctx, in, b);
            c_mem_copy(a, b, 8u);
            c_mem_copy(plain + (i - 1u) * 8u, b + 8u, 8u);
        }
    }
    for (u32 k = 0u; k < 8u; ++k) {
        if (a[k] != 0xa6u) return -1;
    }
    return 0;
}

/* Build 13-byte CCMP Nonce & 32-byte padded AAD (B_1, B_2) for 3-address 802.11 Data MPDU */
static void ccmp_build_nonce_aad(const u8 *hdr80211, u32 hdr_len, const u8 pn[6],
                                 u8 nonce[13], u8 aad_blk[32])
{
    u16 fc = rd_le16(hdr80211);
    u8 is_qos = ((fc & 0x008cu) == 0x0088u && hdr_len >= 26u) ? 1u : 0u;
    u8 prio = is_qos ? (hdr80211[24] & 0x0fu) : 0u;

    nonce[0] = prio;
    c_mem_copy(nonce + 1u, hdr80211 + 10u, 6u); /* A2 (Transmitter Address) */
    nonce[7]  = pn[5];
    nonce[8]  = pn[4];
    nonce[9]  = pn[3];
    nonce[10] = pn[2];
    nonce[11] = pn[1];
    nonce[12] = pn[0];

    c_mem_zero(aad_blk, 32u);
    u16 fc_masked = (fc & 0x8fc7u) | 0x4000u; /* Mask Subtype[6:4], Retry, PwrMgt, MoreData; set Protected */
    u32 aad_len = is_qos ? 24u : 22u;
    aad_blk[0] = 0u;
    aad_blk[1] = (u8)aad_len;
    aad_blk[2] = (u8)(fc_masked & 0xffu);
    aad_blk[3] = (u8)(fc_masked >> 8);
    c_mem_copy(aad_blk + 4u, hdr80211 + 4u, 18u); /* A1(6) + A2(6) + A3(6) */
    aad_blk[22] = hdr80211[22] & 0x0fu;            /* FragNum only (SeqNum masked to 0) */
    aad_blk[23] = 0u;
    if (is_qos) {
        aad_blk[24] = hdr80211[24] & 0x0fu;        /* QoS TID only */
        aad_blk[25] = 0u;
    }
}

/* Encrypts plain[plen] with TK[16], writes [8B CCMP hdr | ciphertext | 8B MIC] (plen + 16 bytes) */
static u32 r8187_ccmp_encrypt(const u8 tk[16], const u8 *hdr80211, u32 hdr_len,
                              u32 pn_lo, u16 pn_hi, u8 key_id,
                              const u8 *plain, u32 plen, u8 *out)
{
    AES128_CTX ctx;
    aes128_setup(&ctx, tk);

    u8 pn[6] = {
        (u8)(pn_lo & 0xffu), (u8)((pn_lo >> 8) & 0xffu),
        (u8)((pn_lo >> 16) & 0xffu), (u8)((pn_lo >> 24) & 0xffu),
        (u8)(pn_hi & 0xffu), (u8)((pn_hi >> 8) & 0xffu)
    };

    /* 8-byte CCMP Header: PN0, PN1, 0, (KeyID<<6)|ExtIV(0x20), PN2, PN3, PN4, PN5 */
    out[0] = pn[0]; out[1] = pn[1]; out[2] = 0u; out[3] = (u8)(((key_id & 3u) << 6) | 0x20u);
    out[4] = pn[2]; out[5] = pn[3]; out[6] = pn[4]; out[7] = pn[5];

    u8 nonce[13], aad_blk[32], x[16], blk[16], s0[16];
    ccmp_build_nonce_aad(hdr80211, hdr_len, pn, nonce, aad_blk);

    /* CBC-MAC: B_0 */
    blk[0] = 0x59u; /* Adata=1, M'=(8-2)/2=3, L'=2-1=1 */
    c_mem_copy(blk + 1u, nonce, 13u);
    blk[14] = (u8)((plen >> 8) & 0xffu);
    blk[15] = (u8)(plen & 0xffu);
    aes128_encrypt(&ctx, blk, x);

    /* B_1, B_2 (AAD) */
    for (u32 b = 0u; b < 2u; ++b) {
        for (u32 k = 0u; k < 16u; ++k) x[k] ^= aad_blk[b * 16u + k];
        aes128_encrypt(&ctx, x, x);
    }

    /* S_0 = E(K, A_0) */
    blk[0] = 0x01u;
    c_mem_copy(blk + 1u, nonce, 13u);
    blk[14] = 0u; blk[15] = 0u;
    aes128_encrypt(&ctx, blk, s0);

    /* Payload CBC-MAC + CTR encryption */
    u32 ctr = 1u;
    for (u32 off = 0u; off < plen; off += 16u, ++ctr) {
        u32 chunk = (plen - off > 16u) ? 16u : (plen - off);
        for (u32 k = 0u; k < chunk; ++k) x[k] ^= plain[off + k];
        aes128_encrypt(&ctx, x, x);

        blk[0] = 0x01u;
        c_mem_copy(blk + 1u, nonce, 13u);
        blk[14] = (u8)((ctr >> 8) & 0xffu);
        blk[15] = (u8)(ctr & 0xffu);
        u8 si[16];
        aes128_encrypt(&ctx, blk, si);
        for (u32 k = 0u; k < chunk; ++k)
            out[8u + off + k] = plain[off + k] ^ si[k];
    }

    for (u32 k = 0u; k < 8u; ++k)
        out[8u + plen + k] = x[k] ^ s0[k];

    return plen + 16u;
}

/* ============================================================================
 * 5b. 48-bit Replay Counter (PN / TSC) Helpers
 * ============================================================================ */
typedef struct {
    u8  initialized;
    u8  pad0;
    u16 hi16;
    u32 lo32;
} WIFI_PN48;

static inline u32 rd_be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

static inline int wifi_pn48_is_newer(u16 cand_hi, u32 cand_lo, const WIFI_PN48 *ref)
{
    if (!ref->initialized)
        return 1;
    if (cand_hi != ref->hi16)
        return (cand_hi > ref->hi16) ? 1 : 0;
    return (cand_lo > ref->lo32) ? 1 : 0;
}

static inline void wifi_pn48_commit(WIFI_PN48 *ref, u16 cand_hi, u32 cand_lo)
{
    ref->initialized = 1u;
    ref->hi16 = cand_hi;
    ref->lo32 = cand_lo;
}

static inline int r8187_ccmp_extract_pn(const u8 *in, u32 in_len, u8 *key_id_out,
                                        u16 *pn_hi_out, u32 *pn_lo_out)
{
    if (in_len < 16u || in[2] != 0u || !(in[3] & 0x20u))
        return 0;
    if (key_id_out)
        *key_id_out = (u8)((in[3] >> 6) & 3u);
    *pn_lo_out = (u32)in[0] | ((u32)in[1] << 8) | ((u32)in[4] << 16) | ((u32)in[5] << 24);
    *pn_hi_out = (u16)in[6] | ((u16)in[7] << 8);
    return 1;
}

static inline int r8187_tkip_extract_tsc(const u8 *in, u32 in_len, u8 *key_id_out,
                                         u16 *tsc_hi_out, u32 *tsc_lo_out)
{
    if (in_len < 20u || !(in[3] & 0x20u))
        return 0;
    if (key_id_out)
        *key_id_out = (u8)((in[3] >> 6) & 3u);
    /* Extended IV: [TSC1, WEPSeed, TSC0, (KeyID<<6)|ExtIV, TSC2, TSC3, TSC4, TSC5] */
    *tsc_lo_out = (u32)in[2] | ((u32)in[0] << 8) | ((u32)in[4] << 16) | ((u32)in[5] << 24);
    *tsc_hi_out = (u16)in[6] | ((u16)in[7] << 8);
    return 1;
}

/* Decrypts in[in_len] ([8B CCMP hdr | ciphertext | 8B MIC]) into out[in_len - 16]; returns 0 on MIC error */
static u32 r8187_ccmp_decrypt(const u8 tk[16], const u8 *hdr80211, u32 hdr_len,
                              const u8 *in, u32 in_len, u8 *out)
{
    if (in_len < 16u || in[2] != 0u || !(in[3] & 0x20u)) return 0u;
    u32 plen = in_len - 16u;

    AES128_CTX ctx;
    aes128_setup(&ctx, tk);

    u8 pn[6] = { in[0], in[1], in[4], in[5], in[6], in[7] };
    u8 nonce[13], aad_blk[32], x[16], blk[16], s0[16];
    ccmp_build_nonce_aad(hdr80211, hdr_len, pn, nonce, aad_blk);

    /* S_0 */
    blk[0] = 0x01u;
    c_mem_copy(blk + 1u, nonce, 13u);
    blk[14] = 0u; blk[15] = 0u;
    aes128_encrypt(&ctx, blk, s0);

    /* B_0 + AAD */
    blk[0] = 0x59u;
    c_mem_copy(blk + 1u, nonce, 13u);
    blk[14] = (u8)((plen >> 8) & 0xffu);
    blk[15] = (u8)(plen & 0xffu);
    aes128_encrypt(&ctx, blk, x);
    for (u32 b = 0u; b < 2u; ++b) {
        for (u32 k = 0u; k < 16u; ++k) x[k] ^= aad_blk[b * 16u + k];
        aes128_encrypt(&ctx, x, x);
    }

    /* CTR decrypt + CBC-MAC accumulate */
    u32 ctr = 1u;
    for (u32 off = 0u; off < plen; off += 16u, ++ctr) {
        u32 chunk = (plen - off > 16u) ? 16u : (plen - off);
        blk[0] = 0x01u;
        c_mem_copy(blk + 1u, nonce, 13u);
        blk[14] = (u8)((ctr >> 8) & 0xffu);
        blk[15] = (u8)(ctr & 0xffu);
        u8 si[16];
        aes128_encrypt(&ctx, blk, si);
        for (u32 k = 0u; k < chunk; ++k) {
            u8 p = in[8u + off + k] ^ si[k];
            out[off + k] = p;
            x[k] ^= p;
        }
        aes128_encrypt(&ctx, x, x);
    }

    u8 diff = 0u;
    for (u32 k = 0u; k < 8u; ++k)
        diff |= (in[8u + plen + k] ^ (x[k] ^ s0[k]));
    if (diff != 0u) {
        c_mem_zero(out, plen);
        return 0u;
    }
    return plen;
}

/* ============================================================================
 * 6. TKIP Group (Broadcast/Multicast) RX Decrypt + IEEE 802.11i Michael MIC
 * ============================================================================ */
static const u16 g_tkip_sbox[256] = {
    0xC6A5,0xF884,0xEE99,0xF68D,0xFF0D,0xD6BD,0xDEB1,0x9154,0x6050,0x0203,0xCEA9,0x567D,0xE719,0xB562,0x4DE6,0xEC9A,
    0x8F45,0x1F9D,0x8940,0xFA87,0xEF15,0xB2EB,0x8EC9,0xFB0B,0x41EC,0xB367,0x5FFD,0x45EA,0x23BF,0x53F7,0xE496,0x9B5B,
    0x75C2,0xE11C,0x3DAE,0x4C6A,0x6C5A,0x7E41,0xF502,0x834F,0x685C,0x51F4,0xD134,0xF908,0xE293,0xAB73,0x6253,0x2A3F,
    0x080C,0x9552,0x4665,0x9D5E,0x3028,0x37A1,0x0A0F,0x2FB5,0x0E09,0x2436,0x1B9B,0xDF3D,0xCD26,0x4E69,0x7FCD,0xEA9F,
    0x121B,0x1D9E,0x5874,0x342E,0x362D,0xDCB2,0xB4EE,0x5BFB,0xA4F6,0x764D,0xB761,0x7DCE,0x527B,0xDD3E,0x5E71,0x1397,
    0xA6F5,0xB968,0x0000,0xC12C,0x4060,0xE31F,0x79C8,0xB6ED,0xD4BE,0x8D46,0x67D9,0x724B,0x94DE,0x98D4,0xB0E8,0x854A,
    0xBB6B,0xC52A,0x4FE5,0xED16,0x86C5,0x9AD7,0x6655,0x1194,0x8ACF,0xE910,0x0406,0xFE81,0xA0F0,0x7844,0x25BA,0x4BE3,
    0xA2F3,0x5DFE,0x80C0,0x058A,0x3FAD,0x21BC,0x7048,0xF104,0x63DF,0x77C1,0xAF75,0x4263,0x2030,0xE51A,0xFD0E,0xBF6D,
    0x814C,0x1814,0x2635,0xC32F,0xBEE1,0x35A2,0x88CC,0x2E39,0x9357,0x55F2,0xFC82,0x7A47,0xC8AC,0xBAE7,0x322B,0xE695,
    0xC0A0,0x1998,0x9ED1,0xA37F,0x4466,0x547E,0x3BAB,0x0B83,0x8CCA,0xC729,0x6BD3,0x283C,0xA779,0xBCE2,0x161D,0xAD76,
    0xDB3B,0x6456,0x744E,0x141E,0x92DB,0x0C0A,0x486C,0xB8E4,0x9F5D,0xBD6E,0x43EF,0xC4A6,0x39A8,0x31A4,0xD337,0xF28B,
    0xD532,0x8B43,0x6E59,0xDAB7,0x018C,0xB164,0x9CD2,0x49E0,0xD8B4,0xACFA,0xF307,0xCF25,0xCAAD,0xF48E,0x47E9,0x1018,
    0x6FD5,0xF088,0x4A6F,0x5C72,0x3824,0x57F1,0x73C7,0x9751,0xCB23,0xA17C,0xE89C,0x3E21,0x96DD,0x61DC,0x0D86,0x0F85,
    0xE090,0x7C42,0x71C4,0xCCAA,0x90D8,0x0605,0xF701,0x1C12,0xC2A3,0x6A5F,0xAEF9,0x69D0,0x1791,0x9958,0x3A27,0x27B9,
    0xD938,0xEB13,0x2BB3,0x2233,0xD2BB,0xA970,0x0789,0x33A7,0x2DB6,0x3C22,0x1592,0xC920,0x8749,0xAAFF,0x5078,0xA57A,
    0x038F,0x59F8,0x0980,0x1A17,0x65DA,0xD731,0x84C6,0xD0B8,0x82C3,0x29B0,0x5A77,0x1E11,0x7BCB,0xA8FC,0x6DD6,0x2C3A
};
static inline u16 tkip_s(u16 v) { return g_tkip_sbox[v & 0xffu] ^ ((g_tkip_sbox[v >> 8] >> 8) | (g_tkip_sbox[v >> 8] << 8)); }
static inline u16 ror16_1(u16 v) { return (u16)((v >> 1) | (v << 15)); }

static inline void michael_block(u32 *l_io, u32 *r_io, u32 m)
{
    u32 l = *l_io ^ m;
    u32 r = *r_io;
    r ^= (l << 17) | (l >> 15);
    l += r;
    r ^= ((l & 0x00ff00ffu) << 8) | ((l & 0xff00ff00u) >> 8);
    l += r;
    r ^= (l << 3) | (l >> 29);
    l += r;
    r ^= (l >> 2) | (l << 30);
    l += r;
    *l_io = l;
    *r_io = r;
}

static void r8187_michael_mic(const u8 mic_key[8], const u8 da[6], const u8 sa[6], u8 prio,
                              const u8 *msdu, u32 msdu_len, u8 mic_out[8])
{
    u32 l = rd_le32(mic_key + 0u);
    u32 r = rd_le32(mic_key + 4u);

    /* 16-byte Michael pseudo-header: DA[6] | SA[6] | Priority(1) | 0(3) */
    michael_block(&l, &r, rd_le32(da + 0u));
    michael_block(&l, &r, (u32)da[4] | ((u32)da[5] << 8) | ((u32)sa[0] << 16) | ((u32)sa[1] << 24));
    michael_block(&l, &r, rd_le32(sa + 2u));
    michael_block(&l, &r, (u32)(prio & 0x0fu));

    u32 full = msdu_len & ~3u;
    for (u32 off = 0u; off < full; off += 4u)
        michael_block(&l, &r, rd_le32(msdu + off));

    u32 rem = msdu_len & 3u;
    u32 last = 0u;
    for (u32 k = 0u; k < rem; ++k)
        last |= (u32)msdu[full + k] << (k * 8u);
    last |= 0x5au << (rem * 8u);
    michael_block(&l, &r, last);
    michael_block(&l, &r, 0u);

    wr_le32(mic_out + 0u, l);
    wr_le32(mic_out + 4u, r);
}

/* Decrypts Downlink Group TKIP MPDU using GTK[0..15] (EK) and verifies Michael MIC using
 * GTK[16..23] (Authenticator Tx / Supplicant Rx Michael key per IEEE 802.11i 8.5.2). */
static u32 r8187_tkip_decrypt_group(const u8 gtk[32], const u8 *hdr80211, u32 hdr_len,
                                    const u8 *in, u32 in_len, u8 *out, u8 *mic_failed_out)
{
    if (mic_failed_out)
        *mic_failed_out = 0u;
    /* [TSC1, WEPSeed, TSC0, (KeyID<<6)|ExtIV, TSC2, TSC3, TSC4, TSC5 | RC4(MSDU + 8B Michael + 4B ICV)] */
    if (in_len < 20u || hdr_len < 24u || !(in[3] & 0x20u)) return 0u;
    const u8 *da = hdr80211 + 4u;
    const u8 *ta = hdr80211 + 10u;
    const u8 *sa = hdr80211 + 16u;
    u16 fc = rd_le16(hdr80211);
    u8 prio = ((fc & 0x008cu) == 0x0088u && hdr_len >= 26u) ? (hdr80211[24] & 0x0fu) : 0u;

    u16 iv16 = (u16)in[2] | ((u16)in[0] << 8);
    u32 iv32 = rd_le32(in + 4u);

    /* Phase 1 */
    u16 ttak[5], tk16[8];
    for (u32 i = 0u; i < 8u; ++i) tk16[i] = rd_le16(gtk + i * 2u);
    ttak[0] = (u16)(iv32 & 0xffffu);
    ttak[1] = (u16)(iv32 >> 16);
    ttak[2] = rd_le16(ta + 0u);
    ttak[3] = rd_le16(ta + 2u);
    ttak[4] = rd_le16(ta + 4u);
    for (u32 i = 0u; i < 8u; ++i) {
        u32 j = (i & 1u) << 1;
        ttak[0] += tkip_s(ttak[4] ^ tk16[0 + j]);
        ttak[1] += tkip_s(ttak[0] ^ tk16[1 + j]);
        ttak[2] += tkip_s(ttak[1] ^ tk16[2 + j]);
        ttak[3] += tkip_s(ttak[2] ^ tk16[3 + j]);
        ttak[4] += tkip_s(ttak[3] ^ tk16[0 + j]) + (u16)i;
    }
    /* Phase 2 */
    u16 ppk[6] = { ttak[0], ttak[1], ttak[2], ttak[3], ttak[4], (u16)(ttak[4] + iv16) };
    ppk[0] += tkip_s(ppk[5] ^ tk16[0]); ppk[1] += tkip_s(ppk[0] ^ tk16[1]);
    ppk[2] += tkip_s(ppk[1] ^ tk16[2]); ppk[3] += tkip_s(ppk[2] ^ tk16[3]);
    ppk[4] += tkip_s(ppk[3] ^ tk16[4]); ppk[5] += tkip_s(ppk[4] ^ tk16[5]);
    ppk[0] += ror16_1(ppk[5] ^ tk16[6]); ppk[1] += ror16_1(ppk[0] ^ tk16[7]);
    ppk[2] += ror16_1(ppk[1]);           ppk[3] += ror16_1(ppk[2]);
    ppk[4] += ror16_1(ppk[3]);           ppk[5] += ror16_1(ppk[4]);

    u8 rc4key[16];
    rc4key[0] = (u8)(iv16 >> 8);
    rc4key[1] = (u8)(((iv16 >> 8) | 0x20u) & 0x7fu);
    rc4key[2] = (u8)(iv16 & 0xffu);
    rc4key[3] = (u8)(((ppk[5] ^ tk16[0]) >> 1) & 0xffu);
    for (u32 i = 0u; i < 6u; ++i)
        wr_le16(rc4key + 4u + i * 2u, ppk[i]);

    u32 body = in_len - 8u;
    c_mem_copy(out, in + 8u, body);
    r8187_rc4_crypt(rc4key, 16u, out, body);
    u32 no_icv = body - 4u;
    u32 want = rd_le32(out + no_icv);
    if (r8187_crc32(out, no_icv) != want || no_icv < 8u) {
        c_mem_zero(out, body);
        return 0u;
    }

    u32 msdu_len = no_icv - 8u;
    u8 calc_mic[8];
    r8187_michael_mic(gtk + 16u, da, sa, prio, out, msdu_len, calc_mic);
    u8 diff = 0u;
    for (u32 k = 0u; k < 8u; ++k)
        diff |= (out[msdu_len + k] ^ calc_mic[k]);
    if (diff != 0u) {
        c_mem_zero(out, body);
        if (mic_failed_out)
            *mic_failed_out = 1u;
        return 0u;
    }
    return msdu_len;
}

#endif /* RTL8187B_CRYPTO_H */

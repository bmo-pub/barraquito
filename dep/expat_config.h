/* Barraquito's Expat 2.11.0 config header (ADR 0035). SCons compiles lib/random_getrandom.c,
   lib/random_arc4random_buf.c or lib/random_rand_s.c to match the random source chosen here. */

#ifndef EXPAT_CONFIG_H
#define EXPAT_CONFIG_H 1

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) &&                                   \
    __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#  define BYTEORDER 4321
#  define WORDS_BIGENDIAN 1
#else
#  define BYTEORDER 1234
#endif

#if defined(_WIN32)
/* rand_s: xmlparse.c and lib/random_rand_s.c select it from _WIN32. */
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) ||                         \
    defined(__OpenBSD__) || defined(__DragonFly__)
#  define HAVE_ARC4RANDOM_BUF 1
#else
#  define HAVE_GETRANDOM 1
#endif

#define XML_CONTEXT_BYTES 1024
#define XML_DTD 1
#define XML_GE 1
#define XML_NS 1

#endif /* EXPAT_CONFIG_H */

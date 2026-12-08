#include <bq/format/bqz.hpp>
#include <bq/format/bqz/detail/lz4.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <span>
#include <string_view>

#if defined(LZ4_VERSION_NUMBER) || defined(LZ4_H_2983827168210)
static_assert(false, "a bqz header includes lz4.h");
#endif
#if defined(XXH32) || defined(XXHASH_H_5627135585666179)
static_assert(false, "a bqz header includes xxhash.h");
#endif

// A program that links its own lz4 next to bqz (ADR 0066). bqz's private copy has internal
// linkage: a duplicate symbol fails the link, a wrong binding fails the checks below.
extern "C" int LZ4_versionNumber(void) {
    return -42;
}

extern "C" unsigned XXH32(void const*, std::size_t, unsigned) {
    return 0xdeadbeefu;
}

BOOST_AUTO_TEST_SUITE(bqz_linkage)

BOOST_AUTO_TEST_CASE(the_program_and_bqz_each_get_their_own_lz4) {
    BOOST_TEST(LZ4_versionNumber() == -42);
    BOOST_TEST(XXH32("abc", 3, 0) == 0xdeadbeefu);

    std::string_view const text = "abc";
    BOOST_TEST(bq::format::bqz::detail::xxh32(std::as_bytes(std::span(text.data(), text.size()))) ==
               0x32D153FFu);
}

BOOST_AUTO_TEST_SUITE_END()

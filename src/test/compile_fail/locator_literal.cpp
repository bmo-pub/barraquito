#include <bq/path.hpp>

using namespace bq::literals;

constexpr auto valid = "users/alice"_loc;

#if defined(TRUNCATED_ESCAPE)
constexpr auto invalid = "a~"_loc;
#elif defined(TRUNCATED_ESCAPE_BEFORE_SELECTOR)
constexpr auto invalid = "a~#"_loc;
#elif defined(UNKNOWN_ESCAPE)
constexpr auto invalid = "ab~4"_loc;
#elif defined(UNKNOWN_WIDE_ESCAPE)
constexpr auto invalid = U"é~9"_loc;
#elif defined(DOLLAR_INSIDE_KEY)
constexpr auto invalid = "it$em"_loc;
#elif defined(DOLLAR_BEFORE_SELECTOR)
constexpr auto invalid = "item$#0"_loc;
#elif defined(DOLLAR_AFTER_SELECTOR)
constexpr auto invalid = "item#$0"_loc;
#elif defined(REPEATED_SELECTOR)
constexpr auto invalid = "item##"_loc;
#elif defined(SECOND_SELECTOR)
constexpr auto invalid = "item#1#2"_loc;
#elif defined(SELECTOR_AFTER_POSITION)
constexpr auto invalid = "$1#"_loc;
#elif defined(MISSING_POSITION)
constexpr auto invalid = u8"$"_loc;
#elif defined(MISSING_NEGATIVE_POSITION)
constexpr auto invalid = "$-"_loc;
#elif defined(PLUS_SIGN)
constexpr auto invalid = "$+1"_loc;
#elif defined(SPACE_IN_INDEX)
constexpr auto invalid = "$ 1"_loc;
#elif defined(TRAILING_INDEX_CHARACTER)
constexpr auto invalid = "item#1x"_loc;
#elif defined(DOUBLE_MINUS)
constexpr auto invalid = L"item#--1"_loc;
#elif defined(NULL_AFTER_INDEX)
constexpr auto invalid = "$1\0"_loc;
#elif defined(POSITIVE_OVERFLOW)
constexpr auto invalid = "$9223372036854775808"_loc;
#elif defined(NEGATIVE_OVERFLOW)
constexpr auto invalid = "k#-9223372036854775809"_loc;
#elif defined(MALFORMED_LATER_COMPONENT)
constexpr auto invalid = u"users/alice/#/$0/x~"_loc;
#elif defined(NON_CONSTEXPR_VARIABLE)
void use() {
    auto invalid = "users/alice#x"_loc;
}
#elif defined(UNTAKEN_RUNTIME_BRANCH)
int use(bool taken) {
    if (taken) {
        auto invalid = "users/alice#x"_loc;
        return static_cast<int>(invalid.text().size());
    }
    return 0;
}
#endif

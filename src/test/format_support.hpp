#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/doc.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/error.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <expected>
#include <ios>
#include <iterator>
#include <memory_resource>
#include <set>
#include <span>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace bq::test {

using documents = boost::mpl::list<bq::doc, bq::pmr::doc>;

inline constexpr std::array all_conditions{
    bq::format::errc::syntax,       bq::format::errc::depth_limit, bq::format::errc::entry_limit,
    bq::format::errc::invalid_text, bq::format::errc::unsupported, bq::format::errc::invalid_value,
    bq::format::errc::sink_full, bq::format::errc::size_limit};

inline bool matches_only(std::error_code const& code, bq::format::errc expected) {
    for (auto const other : all_conditions) {
        if ((code == other) != (other == expected)) {
            return false;
        }
    }
    return true;
}

inline bool matches_none(std::error_code const& code) {
    for (auto const other : all_conditions) {
        if (code == other) {
            return false;
        }
    }
    return true;
}

template <class Profile>
constexpr Profile const& profile_value() noexcept {
    if constexpr (std::same_as<Profile, bq::profile::interop_t>) {
        return bq::profile::interop;
    } else {
        return bq::profile::native;
    }
}

template <class Tree, class Format, class Input, class... Args>
auto read_direct_and_streamed(Format const& format, Input const& input, Args const&... args) {
    auto direct = format.template read<Tree>(input, args...);
    if constexpr (requires { format.template read<Tree>(input_only(input), args...); }) {
        auto streamed = format.template read<Tree>(input_only(input), args...);
        BOOST_TEST((direct == streamed));
    }
    return direct;
}

// Takes at most `capacity` characters, then gives short writes; counts `sync` calls.
class limited_streambuf : public std::streambuf {
public:
    explicit limited_streambuf(std::size_t capacity = std::string::npos) : capacity_(capacity) {}

    std::string const& text() const noexcept { return text_; }
    int syncs() const noexcept { return syncs_; }

protected:
    std::streamsize xsputn(char const* characters, std::streamsize count) override {
        auto const taken = std::min(static_cast<std::size_t>(count), capacity_ - text_.size());
        text_.append(characters, taken);
        return static_cast<std::streamsize>(taken);
    }

    int_type overflow(int_type c) override {
        if (traits_type::eq_int_type(c, traits_type::eof())) {
            return traits_type::not_eof(c);
        }
        char const character = traits_type::to_char_type(c);
        return xsputn(&character, 1) == 1 ? c : traits_type::eof();
    }

    int sync() override {
        ++syncs_;
        return 0;
    }

private:
    std::size_t capacity_;
    std::string text_;
    int syncs_ = 0;
};

// Checks that each code has its expected name, that the names are unique, and that value 99 has
// no name.
template <class E, std::size_t N>
void check_error_names(std::array<std::pair<E, std::string_view>, N> const& expected) {
    std::set<std::string_view> names;
    for (auto const& [code, name] : expected) {
        auto const named = bq::format::error_name(
            std::error_code(static_cast<int>(code), bq::format::category<E>()));
        BOOST_TEST(named == name);
        names.insert(named);
    }
    BOOST_TEST(names.size() == expected.size());
    BOOST_TEST(bq::format::error_name(std::error_code(99, bq::format::category<E>())).empty());
}

template <class... E>
void check_barraquito_categories() {
    for (auto const* category : {&bq::format::category<E>()...}) {
        BOOST_TEST(dynamic_cast<bq::format::error_category const*>(category) != nullptr);
    }
}

} // namespace bq::test

// A backend that records its calls and writes `output_text` to the sink.
namespace bq::test::fake {

enum class profile_seen { none, native, interop };

template <class Profile>
constexpr profile_seen seen() {
    return std::same_as<Profile, bq::profile::native_t> ? profile_seen::native
                                                        : profile_seen::interop;
}

struct read_options {
    int limit = 0;
    int other = 0;
};

struct write_options {
    int indent = 0;
};

constexpr auto fieldset_of(bq::type_tag<read_options>) {
    return bq::fieldset{std::pair{"limit", &read_options::limit},
                        std::pair{"other", &read_options::other}};
}

constexpr auto fieldset_of(bq::type_tag<write_options>) {
    return bq::fieldset{std::pair{"indent", &write_options::indent}};
}

enum class read_errc { failed = 1 };
enum class write_errc { sink_full = 1 };

constexpr bq::format::error_info describe(write_errc code) noexcept {
    if (code == write_errc::sink_full) {
        return {"output is full", bq::format::errc::sink_full};
    }
    return {};
}

constexpr bq::format::error_info describe(read_errc code) noexcept {
    if (code == read_errc::failed) {
        return {"input is \"!\"", bq::format::errc::syntax};
    }
    return {};
}

inline std::error_category const& category(read_errc) noexcept {
    static bq::format::detail::described_category<read_errc> const instance("bq.fake.read");
    return instance;
}

inline std::error_category const& category(write_errc) noexcept {
    static bq::format::detail::described_category<write_errc> const instance("bq.fake.write");
    return instance;
}

using bq::format::make_error_code;

using read_error = bq::format::error;

using write_error = bq::format::write_error;

struct read_call {
    profile_seen profile = profile_seen::none;
    read_options options;
    std::string input;
    bool input_is_string_view = false;
    bool input_is_byte_span = false;
    bool input_is_streambuf = false;
    std::pmr::memory_resource const* resource = nullptr;
};

struct write_call {
    profile_seen profile = profile_seen::none;
    write_options options;
    void const* tree = nullptr;
};

inline read_call last_read;
inline write_call last_write;
inline std::string output_text = "fake";
inline constexpr std::string_view failing_input = "!";

template <class Tree>
std::pmr::memory_resource const* resource_of(Tree const& tree) {
    if constexpr (std::same_as<Tree, bq::pmr::doc>) {
        return tree.get_allocator().resource();
    } else {
        return nullptr;
    }
}

template <class Input, class Profiles>
struct backend {
    static constexpr std::string_view name = "fake";
    static constexpr std::array<std::string_view, 2> extensions{"fake", "fk"};
    using read_options = fake::read_options;
    using write_options = fake::write_options;
    using read_error = fake::read_error;
    using write_error = fake::write_error;
    using read_errc = fake::read_errc;
    using write_errc = fake::write_errc;
    using profiles = Profiles;
    using input = Input;
    using output = bq::format::text_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        last_read = {seen<Profile>(),
                     options,
                     {},
                     std::same_as<std::remove_cvref_t<I>, std::string_view>,
                     std::same_as<std::remove_cvref_t<I>, std::span<std::byte const>>,
                     std::derived_from<std::remove_cvref_t<I>, std::streambuf>,
                     resource_of(root)};
        if constexpr (std::derived_from<std::remove_cvref_t<I>, std::streambuf>) {
            last_read.input.assign(std::istreambuf_iterator<char>(&input),
                                   std::istreambuf_iterator<char>());
        } else {
            for (auto&& element : input) {
                last_read.input.push_back(static_cast<char>(element));
            }
        }
        if (last_read.input == failing_input) {
            return std::unexpected(read_error{make_error_code(read_errc::failed), 0});
        }
        return root;
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        last_write = {seen<Profile>(), options, &tree};
        if (!sink.put_run(output_text.begin(), output_text.end())) {
            return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
        }
        return {};
    }
};

using both_profiles = bq::format::profiles<bq::profile::native_t, bq::profile::interop_t>;

// The fake as a user Format, for `mux::adapter`.
inline constexpr bq::format::frontend<backend<bq::format::text_input, both_profiles>> text_format{};
inline constexpr bq::format::frontend<backend<bq::format::bytes_input, both_profiles>>
    bytes_format{};

} // namespace bq::test::fake

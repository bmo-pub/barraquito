#include <bq/doc.hpp>
#include <bq/format.hpp>
#include <bq/format/mux/adapter.hpp>
#include <bq/make_tree.hpp>

#include "arena_support.hpp"
#include "file_support.hpp"
#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory_resource>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fmt = bq::format;
namespace fid = bq::format::id;
namespace mux = bq::format::mux;
namespace fake = bq::test::fake;

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::mux_failure;

mux::adapter<fake::text_format> const fake_format;

// A user Format that overrides only the `bq::doc` virtuals.
class doc_only_format final : public mux::base {
public:
    class profile final : public mux::profile_base {
    public:
        explicit profile(mux::base const& format) noexcept : format_(format) {}

        std::string_view name() const noexcept override { return "plain"; }
        mux::base const& format() const noexcept override { return format_; }

    private:
        mux::base const& format_;
    };

    std::string_view name() const noexcept override { return "doc_only"; }
    std::span<std::string_view const> extensions() const noexcept override { return {}; }
    std::span<mux::profile_base const* const> profiles() const noexcept override {
        return profiles_;
    }
    mux::data_kind kind() const noexcept override { return mux::data_kind::text; }

    std::expected<void, mux::error> read(mux::read_request const& request) const override {
        request.root = bq::make_doc({{bq::self, std::get<std::string_view>(request.input)}});
        return {};
    }

    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::text_sink& sink) const override {
        sink.put("ok");
        return {};
    }

    std::expected<void, mux::error> write(mux::write_request const&,
                                          mux::bytes_sink&) const override {
        return {};
    }

private:
    profile plain_{*this};
    std::array<mux::profile_base const*, 1> profiles_{&plain_};
};

doc_only_format const doc_only;

template <class Read>
void check_reads_use_the_arena(Read&& read) {
    std::pmr::monotonic_buffer_resource arena;
    auto const reads = read(&arena);
    BOOST_TEST_REQUIRE(!reads.empty());
    for (auto const& tree : reads) {
        BOOST_TEST(tree.get_allocator().resource() == &arena);
        BOOST_TEST(tree.template as<std::string>(bq::single("a"sv)) == "1");
    }
}

std::string file_content(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios_base::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The default Settings are process-wide.
struct empty_default_settings_after {
    empty_default_settings_after() = default;
    empty_default_settings_after(empty_default_settings_after const&) = delete;
    empty_default_settings_after& operator=(empty_default_settings_after const&) = delete;
    ~empty_default_settings_after() { fmt::set_default_settings(bq::doc()); }
};

} // namespace

template <class... Args>
concept pmr_mux_reads = requires(decltype(bq::pmr::mux) const& multiplexer, Args&&... args) {
    multiplexer.read(std::forward<Args>(args)...);
};

template <class... Args>
concept mux_reads = requires(decltype(bq::mux) const& multiplexer, Args&&... args) {
    multiplexer.read(std::forward<Args>(args)...);
};

using allocator = std::pmr::polymorphic_allocator<>;
using resource_pointer = std::pmr::monotonic_buffer_resource*;

static_assert(std::is_same_v<decltype(bq::mux), mux::frontend const>);
static_assert(std::is_same_v<mux::frontend, mux::basic_frontend<bq::doc>>);
static_assert(std::is_same_v<decltype(bq::pmr::mux), mux::basic_frontend<bq::pmr::doc> const>);
static_assert(pmr_mux_reads<std::string_view, fmt::format_id, resource_pointer>);
static_assert(pmr_mux_reads<std::string_view, fmt::format_id, fmt::profile_id, allocator>);
static_assert(
    pmr_mux_reads<std::string_view, fmt::format_id, fmt::profile_id, bq::doc const&, allocator>);
static_assert(pmr_mux_reads<std::filesystem::path, resource_pointer>);
static_assert(!pmr_mux_reads<decltype("a.json"), resource_pointer>);
static_assert(!pmr_mux_reads<decltype(R"({})"), fmt::format_id, resource_pointer>);
static_assert(!pmr_mux_reads<std::string_view, resource_pointer>);
static_assert(!mux_reads<std::string_view, fmt::format_id, resource_pointer>);
static_assert(!mux_reads<std::filesystem::path, resource_pointer>);
static_assert(requires(std::string_view text, std::stringbuf& buffer, std::filesystem::path file) {
    bq::pmr::mux.read(text, fid::json, {});
    bq::pmr::mux.read(buffer, fid::json, {});
    bq::pmr::mux.read(file, fid::json, {});
});

BOOST_AUTO_TEST_SUITE(pmr_mux)

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_read_from_bytes_uses_the_given_allocator) {
    std::pmr::monotonic_buffer_resource arena;
    auto const tree = bq::pmr::mux.read(R"({"a": "1"})"sv, fid::json, &arena);
    BOOST_TEST(tree.get_allocator().resource() == &arena);
    BOOST_TEST(tree.as<std::string>(bq::single("a"sv)) == "1");
}

BOOST_AUTO_TEST_CASE(every_read_form_uses_the_given_allocator) {
    auto const text = R"({"a": "1"})"s;
    bq::doc const settings;
    bq::test::scratch_directory directory;
    auto const file = directory.write("in.json", text);

    check_reads_use_the_arena([&](allocator a) {
        std::vector<bq::pmr::doc> reads;
        reads.push_back(bq::pmr::mux.read(text, fid::json, a));
        reads.push_back(bq::pmr::mux.read(text, fid::json, bq::profile::interop, a));
        reads.push_back(bq::pmr::mux.read(text, fid::json, {}, settings, a));
        return reads;
    });
    check_reads_use_the_arena([&](allocator a) {
        std::vector<bq::pmr::doc> reads;
        std::istringstream first(text);
        reads.push_back(bq::pmr::mux.read(first, fid::json, a));
        std::istringstream second(text);
        reads.push_back(bq::pmr::mux.read(second, fid::json, fmt::profile_id("interop"), a));
        std::istringstream third(text);
        reads.push_back(bq::pmr::mux.read(third, fid::json, {}, settings, a));
        return reads;
    });
    check_reads_use_the_arena([&](allocator a) {
        std::vector<bq::pmr::doc> reads;
        std::stringbuf first(text);
        reads.push_back(bq::pmr::mux.read(first, fid::json, a));
        std::stringbuf second(text);
        reads.push_back(bq::pmr::mux.read(second, fid::json, bq::profile::interop, a));
        std::stringbuf third(text);
        reads.push_back(bq::pmr::mux.read(third, fid::json, {}, settings, a));
        return reads;
    });
    check_reads_use_the_arena([&](allocator a) {
        std::vector<bq::pmr::doc> reads;
        reads.push_back(bq::pmr::mux.read(file, a));
        reads.push_back(bq::pmr::mux.read(file, fid::json, a));
        reads.push_back(bq::pmr::mux.read(file, fid::json, bq::profile::interop, a));
        reads.push_back(bq::pmr::mux.read(file, fid::json, {}, settings, a));
        return reads;
    });
}

BOOST_AUTO_TEST_CASE(without_an_allocator_every_read_form_uses_the_default_resource) {
    auto const text = R"({"a": "1"})"s;
    bq::doc const settings;
    bq::test::scratch_directory directory;
    auto const file = directory.write("in.json", text);
    std::pmr::monotonic_buffer_resource arena;
    std::vector<bq::pmr::doc> reads;
    {
        bq::test::default_resource_scope const scope(&arena);
        reads.push_back(bq::pmr::mux.read(text, fid::json));
        reads.push_back(bq::pmr::mux.read(text, fid::json, {}));
        reads.push_back(bq::pmr::mux.read(text, fid::json, {}, settings));
        std::istringstream in(text);
        reads.push_back(bq::pmr::mux.read(in, fid::json, {}));
        std::stringbuf buffer(text);
        reads.push_back(bq::pmr::mux.read(buffer, fid::json, {}));
        reads.push_back(bq::pmr::mux.read(file));
        reads.push_back(bq::pmr::mux.read(file, fid::json, {}));
        reads.push_back(bq::pmr::mux.read(file, fid::json, {}, settings));
    }
    for (auto const& tree : reads) {
        BOOST_TEST(tree.get_allocator().resource() == &arena);
        BOOST_TEST(tree.as<std::string>(bq::single("a"sv)) == "1");
    }
}

BOOST_AUTO_TEST_CASE(a_read_from_bytes_keeps_the_document_in_the_arena) {
    auto const input = bq::mux.write(bq::test::sample(), fid::json);
    bq::doc const settings;
    bq::test::arena arena;
    (void)bq::pmr::mux.read(input, fid::json, {}, settings, arena.allocator());
    auto const tree = arena.reach(
        [&] { return bq::pmr::mux.read(input, fid::json, {}, settings, arena.allocator()); },
        bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(a_read_from_a_streambuf_keeps_the_document_in_the_arena) {
    auto const input = bq::mux.write(bq::test::sample(), fid::json);
    bq::doc const settings;
    bq::test::arena arena;
    std::stringbuf warm_up(input);
    (void)bq::pmr::mux.read(warm_up, fid::json, {}, settings, arena.allocator());
    std::stringbuf source(input);
    auto const tree = arena.reach(
        [&] { return bq::pmr::mux.read(source, fid::json, {}, settings, arena.allocator()); },
        bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(a_read_from_a_path_keeps_the_document_in_the_arena) {
    bq::test::scratch_directory directory;
    auto const file = directory.write("in.json", bq::mux.write(bq::test::sample(), fid::json));
    bq::doc const settings;
    bq::test::arena arena;
    (void)bq::pmr::mux.read(file, fid::json, {}, settings, arena.allocator());
    auto const tree = arena.reach(
        [&] { return bq::pmr::mux.read(file, fid::json, {}, settings, arena.allocator()); },
        bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}
#endif

#if BQ_FORMAT_CBOR
BOOST_AUTO_TEST_CASE(a_binary_read_keeps_the_document_in_the_arena) {
    auto const input = bq::mux.write<std::vector<std::byte>>(bq::test::sample(), fid::cbor);
    bq::doc const settings;
    bq::test::arena arena;
    (void)bq::pmr::mux.read(input, fid::cbor, {}, settings, arena.allocator());
    auto const tree = arena.reach(
        [&] { return bq::pmr::mux.read(input, fid::cbor, {}, settings, arena.allocator()); },
        bq::test::transient_heap::allowed);
    bq::test::check_sample(tree, &arena.resource);
}
#endif

BOOST_AUTO_TEST_CASE(every_format_round_trips_as_with_bq_mux) {
    for (auto const& [format, document] : bq::test::built_formats()) {
        for (auto const* profile : format.profiles()) {
            BOOST_TEST_CONTEXT(format.name() << ", " << profile->name()) {
                std::pmr::monotonic_buffer_resource arena;
                std::string const data = bq::mux.write(document, format, *profile);
                auto const tree = bq::pmr::mux.read(data, format, *profile, &arena);
                BOOST_TEST(tree.get_allocator().resource() == &arena);
                BOOST_TEST(bq::pmr::mux.write(tree, format, *profile) == data);

                std::ostringstream stream;
                bq::pmr::mux.write(tree, stream, format, *profile);
                std::stringbuf buffer;
                bq::pmr::mux.write(tree, buffer, format, *profile);
                BOOST_TEST(stream.str() == data);
                BOOST_TEST(buffer.str() == data);

                std::istringstream in(data);
                BOOST_TEST((bq::pmr::mux.read(in, format, *profile, &arena) == tree));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(every_format_round_trips_through_a_path_as_with_bq_mux) {
    bq::test::scratch_directory directory;
    for (auto const& [format, document] : bq::test::built_formats()) {
        BOOST_TEST_CONTEXT(format.name()) {
            auto const file = directory.file(std::string(format.name()) + ".data");
            bq::mux.write(document, file, format);
            std::pmr::monotonic_buffer_resource arena;
            auto const tree = bq::pmr::mux.read(file, format, &arena);
            auto const copy = directory.file(std::string(format.name()) + ".copy");
            bq::pmr::mux.write(tree, copy, format);
            BOOST_TEST(file_content(copy) == file_content(file));
        }
    }
}

BOOST_AUTO_TEST_CASE(the_adapter_reads_into_the_allocator_of_the_root) {
    std::pmr::monotonic_buffer_resource arena;
    fake::last_read = {};
    auto const tree = bq::pmr::mux.read("x"sv, fake_format, &arena);
    BOOST_TEST(fake::last_read.resource == &arena);
    BOOST_TEST(fake::last_read.input == "x");
    BOOST_TEST(tree.get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(a_user_format_without_the_pmr_overrides_gives_unsupported_tree) {
    std::pmr::monotonic_buffer_resource arena;
    std::string const input = "text";
    BOOST_TEST((bq::mux.read(input, doc_only) == bq::make_doc({{bq::self, "text"}})));
    BOOST_TEST(bq::mux.write(bq::doc(), doc_only) == "ok");

    auto const read = mux_failure([&] { (void)bq::pmr::mux.read(input, doc_only, &arena); });
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST((read->code == mux::errc::unsupported_tree));
    BOOST_TEST((read->format == &doc_only));
    BOOST_TEST(read->code.message() == "unsupported tree type");

    bq::pmr::doc const tree(&arena);
    auto const write = mux_failure([&] { (void)bq::pmr::mux.write(tree, doc_only); });
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST((write->code == mux::errc::unsupported_tree));
    BOOST_TEST((write->format == &doc_only));

    std::vector<std::byte> bytes;
    auto const bytes_write = mux_failure([&] { bq::pmr::mux.write(tree, bytes, doc_only); });
    BOOST_TEST_REQUIRE(bytes_write.has_value());
    BOOST_TEST((bytes_write->code == mux::errc::unsupported_tree));
}

BOOST_AUTO_TEST_CASE(the_base_defaults_give_unsupported_tree_for_text_and_bytes) {
    std::pmr::monotonic_buffer_resource arena;
    bq::pmr::doc tree(&arena);
    bq::doc const settings;
    std::stringbuf output;
    mux::text_sink text(output);
    mux::bytes_sink bytes(output);
    mux::base const& format = doc_only;

    auto const read = format.read_pmr({"x"sv, *format.profiles()[0], settings, tree});
    auto const text_write = format.write_pmr({tree, *format.profiles()[0], settings}, text);
    auto const bytes_write = format.write_pmr({tree, *format.profiles()[0], settings}, bytes);
    for (auto const* result : {&read, &text_write, &bytes_write}) {
        BOOST_TEST_REQUIRE(!result->has_value());
        BOOST_TEST((result->error().code == mux::errc::unsupported_tree));
        BOOST_TEST((result->error().format == &doc_only));
    }
}

BOOST_FIXTURE_TEST_SUITE(settings, empty_default_settings_after)

BOOST_AUTO_TEST_CASE(explicit_and_scoped_settings_are_used_on_read_and_write) {
    std::pmr::monotonic_buffer_resource arena;
    auto const settings = bq::make_doc({{"fake", {{"limit", "3"}, {"indent", "2"}}}});
    fake::last_read = {};
    (void)bq::pmr::mux.read("x"sv, fake_format, {}, settings, &arena);
    BOOST_TEST(fake::last_read.options.limit == 3);

    bq::pmr::doc const tree(&arena);
    fake::last_write = {};
    (void)bq::pmr::mux.write(tree, fake_format, {}, settings);
    BOOST_TEST(fake::last_write.options.indent == 2);
    BOOST_TEST(fake::last_write.tree == &tree);

    bq::doc const scope_settings = bq::make_doc({{"fake", {{"limit", "4"}}}});
    fmt::scoped_settings const scope(scope_settings);
    (void)bq::pmr::mux.read("x"sv, fake_format, &arena);
    BOOST_TEST(fake::last_read.options.limit == 4);
}

BOOST_AUTO_TEST_CASE(an_unknown_setting_fails_as_with_bq_mux) {
    auto const settings = bq::make_doc({{"fake", {{"limit", "1"}, {"nope", "2"}}}});
    std::pmr::monotonic_buffer_resource arena;
    std::istringstream in("x");
    fake::last_read = {};

    auto const failure = mux_failure(
        [&] { (void)bq::pmr::mux.read(in, fake_format, bq::profile::interop, settings, &arena); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::unknown_setting));
    BOOST_TEST((failure->format == &fake_format));
    BOOST_TEST_REQUIRE(failure->profile != nullptr);
    BOOST_TEST(failure->profile->name() == "interop");
    BOOST_TEST_REQUIRE(failure->setting != nullptr);
    BOOST_TEST((*failure->setting == bq::make_doc({{"fake", {{"nope", "2"}}}})));
    BOOST_TEST(fake::last_read.input.empty());
    BOOST_TEST(in.tellg() == 0);
}

BOOST_AUTO_TEST_CASE(an_invalid_setting_fails_before_the_sink_is_written) {
    bq::doc const scope_settings = bq::make_doc({{"fake", {{"indent", "x"}}}});
    fmt::scoped_settings const scope(scope_settings);
    std::pmr::monotonic_buffer_resource arena;
    bq::pmr::doc const tree(&arena);
    std::string out;

    auto const failure = mux_failure([&] { bq::pmr::mux.write(tree, out, fake_format); });

    BOOST_TEST_REQUIRE(failure.has_value());
    BOOST_TEST((failure->code == mux::errc::invalid_setting));
    BOOST_TEST((failure->format == &fake_format));
    BOOST_TEST(out.empty());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE_END()

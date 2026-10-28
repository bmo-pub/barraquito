#include <bq/doc.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <chrono>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory_resource>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace app {

using namespace std::string_view_literals;

template <class Tree>
concept document = std::same_as<std::remove_cvref_t<Tree>, bq::doc> ||
                   std::same_as<std::remove_cvref_t<Tree>, bq::test::pmr_doc>;

inline auto failure(bq::conversion_reason reason) {
    return std::unexpected(bq::conversion_failure{reason});
}

template <class T, class Tree, class Path>
auto field_or(Tree const& source, Path const& path, T fallback)
    -> std::expected<T, bq::conversion_failure> {
    auto const* field = source.find(path);
    if (!field) {
        return fallback;
    }
    return decode_tree(*field, bq::type_tag<T>{});
}

struct vec3 {
    int x = 0;
    int y = 0;
    int z = 0;

    friend bool operator==(vec3 const&, vec3 const&) = default;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<vec3>)
    -> std::expected<vec3, bq::conversion_failure> {
    auto const x = field_or(source, bq::any("x"sv), 0);
    auto const y = field_or(source, bq::any("y"sv), 0);
    auto const z = field_or(source, bq::any("z"sv), 0);
    for (auto const* component : {&x, &y, &z}) {
        if (!*component) {
            return std::unexpected(component->error());
        }
    }
    return vec3{*x, *y, *z};
}

struct quaternion {
    int w;
    int x;
    int y;
    int z;

    friend bool operator==(quaternion const&, quaternion const&) = default;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<quaternion>)
    -> std::expected<quaternion, bq::conversion_failure> {
    try {
        return quaternion{
            source.template as<int>(bq::single("w"sv)), source.template as<int>(bq::single("x"sv)),
            source.template as<int>(bq::single("y"sv)), source.template as<int>(bq::single("z"sv))};
    } catch (bq::resolution_error const& error) {
        return failure(error.reason() == bq::resolution_errc::missing
                           ? bq::conversion_reason::missing_field
                           : bq::conversion_reason::invalid_structure);
    } catch (bq::conversion_error const& error) {
        return failure(error.reason());
    }
}

struct rotation {
    std::variant<vec3, quaternion> value;

    friend bool operator==(rotation const&, rotation const&) = default;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<rotation>)
    -> std::expected<rotation, bq::conversion_failure> {
    auto const* euler = source.find(bq::any("euler"sv));
    auto const* turn = source.find(bq::any("quaternion"sv));
    if (euler && turn) {
        return failure(bq::conversion_reason::invalid_structure);
    }
    if (turn) {
        return decode_tree(*turn, bq::type_tag<quaternion>{}).transform([](quaternion value) {
            return rotation{value};
        });
    }
    if (euler) {
        return decode_tree(*euler, bq::type_tag<vec3>{}).transform([](vec3 value) {
            return rotation{value};
        });
    }
    return rotation{};
}

struct pose {
    std::string frame;
    vec3 translation;
    rotation orientation;

    friend bool operator==(pose const&, pose const&) = default;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<pose>)
    -> std::expected<pose, bq::conversion_failure> {
    Tree const empty;
    auto const* translation = source.find(bq::any("translation"sv));
    auto const* orientation = source.find(bq::any("rotation"sv));
    auto decoded_translation =
        decode_tree(translation ? *translation : empty, bq::type_tag<vec3>{});
    if (!decoded_translation) {
        return std::unexpected(decoded_translation.error());
    }
    auto decoded_orientation =
        decode_tree(orientation ? *orientation : empty, bq::type_tag<rotation>{});
    if (!decoded_orientation) {
        return std::unexpected(decoded_orientation.error());
    }
    return pose{source.template as<std::string>(), *decoded_translation, *decoded_orientation};
}

struct endpoint {
    endpoint(std::string host, int port) : host(std::move(host)), port(port) {}

    std::string host;
    int port;

    friend bool operator==(endpoint const&, endpoint const&) = default;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<endpoint>)
    -> std::expected<endpoint, bq::conversion_failure> {
    auto host = source.template as<std::string>(std::nullopt);
    if (!host || host->empty()) {
        return failure(bq::conversion_reason::missing_field);
    }
    return endpoint(*std::move(host), source.template as<int>(bq::any("port"sv), 80));
}

struct strict_port {
    int value;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<strict_port>)
    -> std::expected<strict_port, bq::conversion_failure> {
    return strict_port{source.template as<int>(bq::single("port"sv))};
}

struct counted {
    int value;
    static inline int decodes = 0;
};

template <document Tree>
auto decode_tree(Tree const& source, bq::type_tag<counted>)
    -> std::expected<counted, bq::conversion_failure> {
    ++counted::decodes;
    return counted{source.template as<int>(std::nullopt).value_or(0)};
}

struct series {
    std::string name;
    bq::flexarray<int> samples;
};

template <document Tree>
auto decode_tree(Tree&& source, bq::type_tag<series>)
    -> std::expected<series, bq::conversion_failure> {
    auto name = std::as_const(source).template as<std::string>();
    auto samples =
        std::forward<Tree>(source).template as<bq::flexarray<int>>(bq::single("samples"sv));
    return series{std::move(name), std::move(samples)};
}

struct series_view {
    std::string_view name;
    std::span<int const> samples;
};

template <document Tree>
    requires std::is_lvalue_reference_v<Tree&&>
auto decode_tree(Tree&& source, bq::type_tag<series_view>)
    -> std::expected<series_view, bq::conversion_failure> {
    return series_view{source.template as<std::string_view>(),
                       source.template as<std::span<int const>>(bq::single("samples"sv))};
}

template <document Tree>
auto encode_tree(Tree& target, vec3 const& value) -> std::expected<void, bq::conversion_failure> {
    target.put(bq::single("x"sv), value.x);
    target.put(bq::single("y"sv), value.y);
    target.put(bq::single("z"sv), value.z);
    return {};
}

template <document Tree>
auto encode_tree(Tree& target, quaternion const& value)
    -> std::expected<void, bq::conversion_failure> {
    if (value == quaternion{0, 0, 0, 0}) {
        return failure(bq::conversion_reason::out_of_range);
    }
    for (auto const& [key, component] :
         {std::pair{"w"sv, value.w}, {"x"sv, value.x}, {"y"sv, value.y}, {"z"sv, value.z}}) {
        target.put(bq::single(key), component);
    }
    return {};
}

template <document Tree>
auto encode_tree(Tree& target, rotation const& value)
    -> std::expected<void, bq::conversion_failure> {
    target.erase(bq::any("euler"sv));
    target.erase(bq::any("quaternion"sv));
    return std::visit(
        [&](auto const& alternative) {
            constexpr auto key = std::same_as<std::remove_cvref_t<decltype(alternative)>, vec3>
                                     ? "euler"sv
                                     : "quaternion"sv;
            return encode_tree(target[bq::single(key)], alternative);
        },
        value.value);
}

template <document Tree>
auto encode_tree(Tree& target, pose const& value) -> std::expected<void, bq::conversion_failure> {
    target.put(value.frame);
    target.put(bq::single("translation"sv), value.translation);
    return encode_tree(target[bq::single("rotation"sv)], value.orientation);
}

template <document Tree>
auto encode_tree(Tree& target, endpoint const& value)
    -> std::expected<void, bq::conversion_failure> {
    target.put(value.host);
    target.put(bq::single("port"sv), value.port);
    return {};
}

struct tripwire {};

template <document Tree>
auto encode_tree(Tree& target, tripwire) -> std::expected<void, bq::conversion_failure> {
    target.put(bq::single("before"sv), 1);
    throw std::runtime_error("tripwire");
}

struct settings {
    std::vector<std::pair<std::string, int>> entries;
};

// Precondition: the target's Payload uses the Tree's allocator, so the swap commit is valid.
template <document Tree>
auto encode_tree(Tree& target, settings const& value)
    -> std::expected<void, bq::conversion_failure> {
    static_assert(std::is_nothrow_swappable_v<Tree>);
    Tree staged(target.get_allocator());
    staged.put("settings");
    for (auto const& [key, number] : value.entries) {
        if (number < 0) {
            return failure(bq::conversion_reason::out_of_range);
        }
        staged.put(bq::append(std::string_view(key)), number);
    }
    swap(target, staged);
    return {};
}

using bq::test::tree_of;

struct word {
    std::string text;
};

template <tree_of<word> Tree, class Value>
    requires std::same_as<std::remove_cvref_t<Value>, std::string>
auto encode_tree(Tree& target, Value&& value) -> std::expected<void, bq::conversion_failure> {
    target.payload().text = std::forward<Value>(value);
    return {};
}

template <tree_of<word> Tree>
auto decode_tree(Tree&& source, bq::type_tag<std::string>)
    -> std::expected<std::string, bq::conversion_failure> {
    return std::forward_like<Tree>(source.payload().text);
}

struct sentence {
    std::vector<std::string> words;
};

template <tree_of<word> Tree, class Value>
    requires std::same_as<std::remove_cvref_t<Value>, sentence>
auto encode_tree(Tree& target, Value&& value) -> std::expected<void, bq::conversion_failure> {
    target.children().clear();
    for (auto& text : value.words) {
        target.put(bq::append(), std::forward_like<Value>(text));
    }
    return {};
}

template <tree_of<word> Tree>
auto decode_tree(Tree&& source, bq::type_tag<sentence>)
    -> std::expected<sentence, bq::conversion_failure> {
    sentence result;
    for (auto& child : source.children()) {
        result.words.push_back(std::forward_like<Tree>(child).template as<std::string>());
    }
    return result;
}

} // namespace app

namespace bq {

template <app::document Tree, class Rep, class Period>
auto decode_tree(Tree const& source, type_tag<std::chrono::duration<Rep, Period>>)
    -> std::expected<std::chrono::duration<Rep, Period>, conversion_failure> {
    using namespace std::chrono;
    using namespace std::string_view_literals;
    auto const h = app::field_or(source, any("hours"sv), 0LL);
    auto const m = app::field_or(source, any("minutes"sv), 0LL);
    auto const s = app::field_or(source, any("seconds"sv), 0LL);
    for (auto const* component : {&h, &m, &s}) {
        if (!*component) {
            return std::unexpected(component->error());
        }
    }
    return duration_cast<duration<Rep, Period>>(hours(*h) + minutes(*m) + seconds(*s));
}

template <app::document Tree, class Rep, class Period>
auto encode_tree(Tree& target, std::chrono::duration<Rep, Period> value)
    -> std::expected<void, conversion_failure> {
    using namespace std::chrono;
    using namespace std::string_view_literals;
    auto const total = duration_cast<seconds>(value);
    auto const h = duration_cast<hours>(total);
    auto const m = duration_cast<minutes>(total - h);
    auto const s = total - h - m;
    for (auto const& [key, count] :
         {std::pair<std::string_view, seconds::rep>{"hours"sv, h.count()},
          {"minutes"sv, m.count()},
          {"seconds"sv, s.count()}}) {
        if (count == 0) {
            target.erase(any(key));
        } else {
            target.put(single(key), count);
        }
    }
    return {};
}

} // namespace bq

namespace {

using namespace std::string_view_literals;

using bq::test::has_reason;
using bq::test::readable_as;
using bq::test::readable_under_no_policy;

auto const euler_and_quaternion = [] {
    return bq::make_doc({
        {"euler", {{"x", 1}}},
        {"quaternion", {{"w", 1}, {"x", 0}, {"y", 0}, {"z", 0}}},
    });
};

BOOST_AUTO_TEST_SUITE(structural_decoding)

BOOST_AUTO_TEST_CASE(nested_codecs_read_payload_and_descendants) {
    auto const pose = bq::make_doc({
        {bq::self, "base"},
        {"translation", {{"x", 15}, {"z", -2}}},
        {"rotation", {{"quaternion", {{"w", 1}, {"x", 0}, {"y", 5}, {"z", 0}}}}},
    });
    BOOST_TEST(
        (pose.as<app::pose>() == app::pose{"base", {15, 0, -2}, {app::quaternion{1, 0, 5, 0}}}));
}

BOOST_AUTO_TEST_CASE(alternative_representations_select_by_present_entries) {
    auto const euler = bq::make_doc({{"euler", {{"y", 25}}}});
    auto const turn = bq::make_doc({{"quaternion", {{"w", 0}, {"x", 1}, {"y", 0}, {"z", 0}}}});
    BOOST_TEST((euler.as<app::rotation>() == app::rotation{app::vec3{0, 25, 0}}));
    BOOST_TEST((turn.as<app::rotation>() == app::rotation{app::quaternion{0, 1, 0, 0}}));
    BOOST_TEST((bq::doc().as<app::rotation>() == app::rotation{}));
}

BOOST_AUTO_TEST_CASE(conflicting_alternatives_report_invalid_structure_under_every_policy) {
    auto const root = euler_and_quaternion();
    auto const nested = bq::make_doc({{"pose", {{"rotation", {}}}}});
    auto conflicted = nested;
    conflicted[bq::any("pose"sv) / bq::any("rotation"sv)] = root;
    auto const at = bq::any("pose"sv) / bq::any("rotation"sv);
    app::rotation const spare{app::vec3{9, 9, 9}};

    BOOST_CHECK_EXCEPTION(std::ignore = root.as<app::rotation>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_structure));
    BOOST_CHECK_EXCEPTION(std::ignore = conflicted.as<app::rotation>(at), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_structure));
    BOOST_TEST(!root.as<app::rotation>(std::nullopt).has_value());
    BOOST_TEST(!conflicted.as<app::rotation>(at, std::nullopt).has_value());
    BOOST_TEST((root.as<app::rotation>(spare) == spare));
    BOOST_TEST((conflicted.as<app::rotation>(at, spare) == spare));
    BOOST_TEST((nested.as<app::rotation>(at) == app::rotation{}));
    static_assert(!readable_as<bq::doc const&, app::rotation, std::nullptr_t>);
    static_assert(!readable_as<bq::doc const&, app::rotation, bq::any_segment<std::string_view>,
                               std::nullptr_t>);
}

BOOST_AUTO_TEST_CASE(missing_required_fields_report_missing_field_under_every_policy) {
    auto const root = bq::make_doc({{"x", 0}, {"y", 0}, {"z", 1}});
    auto const nested = bq::make_doc({{"turn", {{"x", 0}, {"y", 0}, {"z", 1}}}});
    auto const turn = bq::any("turn"sv);
    app::quaternion const spare{1, 0, 0, 0};

    BOOST_CHECK_EXCEPTION(std::ignore = root.as<app::quaternion>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::missing_field));
    BOOST_CHECK_EXCEPTION(std::ignore = nested.as<app::quaternion>(turn), bq::conversion_error,
                          has_reason(bq::conversion_reason::missing_field));
    BOOST_CHECK_EXCEPTION(std::ignore = bq::doc().as<app::endpoint>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::missing_field));
    BOOST_TEST(!root.as<app::quaternion>(std::nullopt).has_value());
    BOOST_TEST(!nested.as<app::quaternion>(turn, std::nullopt).has_value());
    BOOST_TEST((root.as<app::quaternion>(spare) == spare));
    BOOST_TEST((nested.as<app::quaternion>(turn, spare) == spare));
}

BOOST_AUTO_TEST_CASE(nested_failures_propagate_as_returned_failures) {
    auto const invalid_component = bq::make_doc({{"translation", {{"x", "wide"}}}});
    auto const missing_component =
        bq::make_doc({{"rotation", {{"quaternion", {{"w", 1}, {"x", 0}}}}}});
    BOOST_CHECK_EXCEPTION(std::ignore = invalid_component.as<app::pose>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_text));
    BOOST_CHECK_EXCEPTION(std::ignore = missing_component.as<app::pose>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::missing_field));
    BOOST_TEST(!missing_component.as<app::pose>(std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE(translated_exceptions_keep_their_conversion_reason) {
    auto const root = bq::make_doc({{"w", 1}, {"x", "wide"}, {"y", 0}, {"z", 0}});
    BOOST_CHECK_EXCEPTION(std::ignore = root.as<app::quaternion>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_text));
    auto duplicated = bq::make_doc({{"w", 1}, {"w", 2}, {"x", 0}, {"y", 0}, {"z", 0}});
    BOOST_CHECK_EXCEPTION(std::ignore = duplicated.as<app::quaternion>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_structure));
}

BOOST_AUTO_TEST_CASE(fallback_reads_inside_a_codec_absorb_every_ordinary_failure) {
    auto const missing = bq::make_doc({{bq::self, "example.org"}});
    auto const invalid = bq::make_doc({{bq::self, "example.org"}, {"port", "http"}});
    auto const present = bq::make_doc({{bq::self, "example.org"}, {"port", 8080}});
    BOOST_TEST((missing.as<app::endpoint>() == app::endpoint("example.org", 80)));
    BOOST_TEST((invalid.as<app::endpoint>() == app::endpoint("example.org", 80)));
    BOOST_TEST((present.as<app::endpoint>() == app::endpoint("example.org", 8080)));
}

BOOST_AUTO_TEST_CASE(missing_only_defaults_still_report_invalid_fields) {
    BOOST_TEST((bq::make_doc({{"y", 2}}).as<app::vec3>() == app::vec3{0, 2, 0}));
    BOOST_CHECK_EXCEPTION(std::ignore = bq::make_doc({{"y", "two"}}).as<app::vec3>(),
                          bq::conversion_error, has_reason(bq::conversion_reason::invalid_text));
}

BOOST_AUTO_TEST_CASE(uncaught_codec_exceptions_escape_optional_and_fallback_reads) {
    auto const root = bq::make_doc({{"server", {}}});
    auto const server = bq::any("server"sv);
    BOOST_CHECK_THROW(std::ignore = root.as<app::strict_port>(server, std::nullopt),
                      bq::resolution_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::strict_port>(server, app::strict_port{1}),
                      bq::resolution_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::strict_port>(std::nullopt), bq::resolution_error);
    BOOST_TEST(root.as<app::strict_port>(bq::any("missing"sv), app::strict_port{1}).value == 1);
}

BOOST_AUTO_TEST_CASE(missing_sources_apply_the_policy_without_decoding) {
    auto const root = bq::make_doc({{"present", 5}});
    app::counted::decodes = 0;
    BOOST_TEST(root.as<app::counted>(bq::any("missing"sv), app::counted{7}).value == 7);
    BOOST_TEST(!root.as<app::counted>(bq::any("missing"sv), std::nullopt).has_value());
    BOOST_CHECK_THROW(std::ignore = root.as<app::counted>(bq::any("missing"sv)),
                      bq::resolution_error);
    BOOST_TEST(app::counted::decodes == 0);
    BOOST_TEST(root.as<app::counted>(bq::any("present"sv), app::counted{7}).value == 5);
    BOOST_TEST(app::counted::decodes == 1);
}

BOOST_AUTO_TEST_CASE(decoding_an_empty_tree_differs_from_a_caller_fallback) {
    auto const root = bq::make_doc({{"other", 1}});
    app::vec3 const spare{1, 1, 1};
    BOOST_TEST((root.as<app::vec3>(bq::any("translation"sv), spare) == spare));
    auto const* found = root.find(bq::any("translation"sv));
    BOOST_TEST(((found ? found->as<app::vec3>() : bq::doc().as<app::vec3>()) == app::vec3{}));
}

BOOST_AUTO_TEST_CASE(codecs_construct_results_without_a_default_constructor) {
    static_assert(!std::default_initializable<app::endpoint>);
    auto const server = bq::make_doc({{bq::self, "example.org"}, {"port", 443}});
    BOOST_TEST((server.as<app::endpoint>() == app::endpoint("example.org", 443)));
    BOOST_TEST(server.as<app::endpoint>(std::nullopt)->port == 443);
}

BOOST_AUTO_TEST_CASE(nested_reads_keep_the_source_value_category) {
    auto make_sample = [] {
        bq::doc root;
        root.put("pressure");
        root.put(bq::single("samples"sv), bq::flexarray<int>(bq::test::heap_count<int>, 3));
        return root;
    };
    auto source = make_sample();
    auto const* stored = source.at(bq::single("samples"sv)).payload().data();
    auto copied = source.as<app::series>();
    BOOST_TEST(copied.samples.size() == bq::test::heap_count<int>);
    BOOST_TEST(static_cast<void const*>(copied.samples.data()) != stored);

    auto moved = std::move(source).as<app::series>();
    BOOST_TEST(moved.name == "pressure");
    BOOST_TEST(static_cast<void const*>(moved.samples.data()) == stored);
}

BOOST_AUTO_TEST_CASE(nested_borrows_are_available_only_from_lvalue_trees) {
    auto root = bq::make_doc({{bq::self, "pressure"}});
    root.put(bq::single("samples"sv), bq::flexarray<int>(3, 7));
    auto const view = std::as_const(root).as<app::series_view>();
    BOOST_TEST(view.name == "pressure");
    BOOST_TEST(view.samples.data() ==
               std::as_const(root).as<std::span<int const>>(bq::single("samples"sv)).data());
    static_assert(readable_as<bq::doc&, app::series_view>);
    static_assert(readable_under_no_policy<bq::doc, app::series_view>);
    static_assert(readable_under_no_policy<bq::doc const, app::series_view>);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(structural_encoding)

using bq::test::keys_of;

BOOST_AUTO_TEST_CASE(nested_codecs_write_payload_and_descendants) {
    app::pose const value{"base", {15, 0, -2}, {app::quaternion{1, 0, 5, 0}}};
    bq::doc root;
    auto& written = root.put(bq::single("pose"sv), value);
    BOOST_TEST(&written == &root.at(bq::single("pose"sv)));
    BOOST_TEST(written.as<std::string>() == "base");
    BOOST_TEST(written.as<int>(bq::locator("translation/z")) == -2);
    BOOST_TEST(written.as<int>(bq::locator("rotation/quaternion/y")) == 5);
    BOOST_TEST((root.as<app::pose>(bq::single("pose"sv)) == value));
}

BOOST_AUTO_TEST_CASE(updating_codecs_preserve_unrelated_content_and_the_entry_key) {
    auto root = bq::make_doc({
        {"server", {{bq::self, "old.example"}, {"comment", "keep"}, {"port", 1}}},
    });
    root.put(bq::single("server"sv), app::endpoint("example.org", 443));
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"server"}));
    auto const& server = root.at(bq::single("server"sv));
    BOOST_TEST(keys_of(server.children()) == (std::vector<std::string>{"comment", "port"}));
    BOOST_TEST(server.as<std::string>(bq::single("comment"sv)) == "keep");
    BOOST_TEST((server.as<app::endpoint>() == app::endpoint("example.org", 443)));
}

BOOST_AUTO_TEST_CASE(scalar_codecs_preserve_children) {
    auto root = bq::make_doc({{bq::self, "old"}, {"child", 1}});
    root.put(42);
    BOOST_TEST(root.as<int>() == 42);
    BOOST_TEST(root.as<int>(bq::single("child"sv)) == 1);
}

BOOST_AUTO_TEST_CASE(replacing_codecs_remove_stale_components) {
    using namespace std::chrono_literals;
    auto root = bq::make_doc({{"note", "keep"}});
    root.put(1h + 5min + 3s);
    BOOST_TEST(keys_of(root.children()) ==
               (std::vector<std::string>{"note", "hours", "minutes", "seconds"}));
    BOOST_TEST((root.as<std::chrono::seconds>() == 1h + 5min + 3s));

    root.put(5min);
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"note", "minutes"}));
    BOOST_TEST((root.as<std::chrono::seconds>() == 5min));
    BOOST_TEST((bq::doc().as<std::chrono::minutes>() == 0min));
}

BOOST_AUTO_TEST_CASE(alternative_representations_replace_the_other_alternative) {
    bq::doc root;
    root.put(app::rotation{app::quaternion{1, 0, 0, 0}});
    root.put(app::rotation{app::vec3{0, 0, 1}});
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"euler"}));
    BOOST_TEST((root.as<app::rotation>() == app::rotation{app::vec3{0, 0, 1}}));
}

BOOST_AUTO_TEST_CASE(failed_in_place_encoding_keeps_earlier_mutations) {
    bq::doc root;
    app::pose const invalid{"moved", {1, 2, 3}, {app::quaternion{0, 0, 0, 0}}};
    BOOST_CHECK_EXCEPTION(root.put(invalid), bq::conversion_error,
                          has_reason(bq::conversion_reason::out_of_range));
    BOOST_TEST(root.as<std::string>() == "moved");
    BOOST_TEST((root.as<app::vec3>(bq::single("translation"sv)) == app::vec3{1, 2, 3}));
    BOOST_TEST(root.find(bq::single("rotation"sv)) != nullptr);

    BOOST_CHECK_THROW(root.put(bq::single("wire"sv), app::tripwire{}), std::runtime_error);
    BOOST_TEST(root.as<int>(bq::locator("wire/before")) == 1);
}

BOOST_AUTO_TEST_CASE(atomic_codecs_leave_the_target_unchanged_on_failure) {
    auto root = bq::make_doc({{bq::self, "old"}, {"stale", 1}});
    auto const original = root;
    BOOST_CHECK_EXCEPTION(root.put(app::settings{{{"a", 1}, {"b", -1}}}), bq::conversion_error,
                          has_reason(bq::conversion_reason::out_of_range));
    BOOST_TEST((root == original));

    root.put(app::settings{{{"a", 1}, {"b", 2}}});
    BOOST_TEST(root.as<std::string>() == "settings");
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"a", "b"}));
}

BOOST_AUTO_TEST_CASE(atomic_codecs_survive_allocation_failure_during_staging) {
    bq::test::switchable_resource resource;
    bq::test::pmr_doc root{std::pmr::polymorphic_allocator<>(&resource)};
    root.put(bq::single("kept"sv), 1);
    auto const original = root;
    resource.failing = true;
    BOOST_CHECK_THROW(root.put(app::settings{{{bq::test::long_text('k'), 1}}}), std::bad_alloc);
    resource.failing = false;
    BOOST_TEST((root == original));
}

BOOST_AUTO_TEST_CASE(creating_resolution_precedes_and_outlives_a_failed_encoding) {
    bq::doc root;
    BOOST_CHECK_THROW(root.put(bq::single("a"sv) / bq::single("b"sv), app::settings{{{"x", -1}}}),
                      bq::conversion_error);
    auto const* created = root.find(bq::single("a"sv) / bq::single("b"sv));
    BOOST_TEST_REQUIRE(created != nullptr);
    BOOST_TEST((*created == bq::doc()));
}

template <class Tree>
void check_resource(Tree const& tree, std::pmr::memory_resource* resource) {
    BOOST_TEST(tree.get_allocator().resource() == resource);
    BOOST_TEST(tree.payload().get_allocator().resource() == resource);
    for (auto const& [key, child] : tree.children()) {
        BOOST_TEST(key.get_allocator().resource() == resource);
        check_resource(child, resource);
    }
}

BOOST_AUTO_TEST_CASE(pmr_documents_keep_the_destination_resource) {
    using namespace std::chrono_literals;
    bq::test::counting_resource arena;
    bq::test::switchable_resource failing_default(true);
    bq::test::default_resource_scope scope(&failing_default);
    bq::test::pmr_doc root{std::pmr::polymorphic_allocator<>(&arena)};
    auto const long_key = bq::test::long_text('k');
    root.put(bq::single("pose"sv),
             app::pose{bq::test::long_text('f'), {1, 2, 3}, {app::vec3{0, 0, 1}}});
    root.put(bq::single("timeout"sv), 2h + 30s);
    root.put(bq::single("settings"sv), app::settings{{{long_key, 1}}});
    BOOST_TEST(root.as<int>(bq::single("settings"sv) / bq::single(std::string_view(long_key))) ==
               1);
    check_resource(root, &arena);
    BOOST_TEST(arena.live() > 0u);
}

BOOST_AUTO_TEST_CASE(generic_tree_codecs_forward_their_input) {
    using word_tree = bq::tree<app::word>;
    app::sentence value{{bq::test::long_text('a'), bq::test::long_text('b')}};
    auto const* first = value.words[0].data();

    word_tree copied;
    copied.put(value);
    BOOST_TEST(copied.children().size() == 2u);
    BOOST_TEST(static_cast<void const*>(copied.children()[0].payload().text.data()) != first);

    word_tree moved;
    moved.put(app::sentence{{"stale"}});
    moved.put(std::move(value));
    BOOST_TEST(moved.children().size() == 2u);
    BOOST_TEST(static_cast<void const*>(moved.children()[0].payload().text.data()) == first);
    BOOST_TEST(moved.as<app::sentence>().words[1] == bq::test::long_text('b'));

    auto const* stored = moved.children()[1].payload().text.data();
    auto extracted = std::move(moved).as<app::sentence>();
    BOOST_TEST(static_cast<void const*>(extracted.words[1].data()) == stored);
    static_assert(!bq::test::writable<bq::doc&, app::sentence>);
    static_assert(!bq::test::writable<word_tree&, app::pose>);
}

BOOST_AUTO_TEST_SUITE_END()

} // namespace

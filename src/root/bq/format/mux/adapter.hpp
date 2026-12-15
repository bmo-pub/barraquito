#pragma once

#include <bq/codec.hpp>
#include <bq/codec/fieldset.hpp>
#include <bq/format.hpp>
#include <bq/format/profile.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <streambuf>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace bq::format::mux {

template <auto const& StaticFormat>
class adapter final : public base {
public:
    adapter() noexcept = default;
    adapter(adapter const&) = delete;
    adapter& operator=(adapter const&) = delete;

    std::string_view name() const noexcept override { return format_type::name; }

    std::span<std::string_view const> extensions() const noexcept override {
        return format_type::extensions;
    }

    std::span<profile_base const* const> profiles() const noexcept override {
        return profile_pointers_;
    }

    data_kind kind() const noexcept override {
        return format_type::is_text ? data_kind::text : data_kind::bytes;
    }

    std::expected<void, mux::error> check_settings(bq::doc const& settings) const override;
    std::expected<void, mux::error> read(read_request const& request) const override;
    std::expected<void, mux::error> write(write_request const& request,
                                          text_sink& sink) const override;
    std::expected<void, mux::error> write(write_request const& request,
                                          bytes_sink& sink) const override;
    std::expected<void, mux::error> read_pmr(pmr_read_request const& request) const override;
    std::expected<void, mux::error> write_pmr(pmr_write_request const& request,
                                              text_sink& sink) const override;
    std::expected<void, mux::error> write_pmr(pmr_write_request const& request,
                                              bytes_sink& sink) const override;

private:
    using format_type = std::remove_cvref_t<decltype(StaticFormat)>;
    using tags = typename format_type::profiles;

    class profile final : public profile_base {
    public:
        profile(base const& format, std::string_view name) noexcept
            : format_(format), name_(name) {}

        std::string_view name() const noexcept override { return name_; }
        base const& format() const noexcept override { return format_; }

    private:
        base const& format_;
        std::string_view name_;
    };

    static constexpr std::array<std::string_view, tags::size> tag_names() {
        std::array<std::string_view, tags::size> names{};
        std::size_t index = 0;
        tags::for_each([&]<class Tag>(std::type_identity<Tag>) { names[index++] = Tag::name; });
        return names;
    }

    template <std::size_t... I>
    std::array<profile, tags::size> make_profiles(std::index_sequence<I...>) const noexcept {
        constexpr auto names = tag_names();
        return {profile(*this, names[I])...};
    }

    template <std::size_t... I>
    std::array<profile_base const*, tags::size>
    make_pointers(std::index_sequence<I...>) const noexcept {
        return {&profiles_[I]...};
    }

    template <class Tag>
    static constexpr Tag make_tag() noexcept {
        if constexpr (std::is_constructible_v<Tag, format::detail::profile_construct>) {
            return Tag(format::detail::profile_construct());
        } else {
            return Tag{};
        }
    }

    template <class Visit>
    std::expected<void, mux::error> with_tag(profile_base const& chosen, Visit&& visit) const {
        auto const position = std::ranges::find(profile_pointers_, &chosen);
        assert(position != profile_pointers_.end());
        auto const index = static_cast<std::size_t>(position - profile_pointers_.begin());
        std::expected<void, mux::error> result;
        std::size_t current = 0;
        tags::for_each([&]<class Tag>(std::type_identity<Tag>) {
            if (current++ == index) {
                result = visit(make_tag<Tag>());
            }
        });
        return result;
    }

    template <class FormatError>
    mux::error copy_error(FormatError const& failure, profile_base const& chosen) const {
        mux::error copy{{failure.code, failure.offset}};
        if constexpr (requires { failure.line; }) {
            copy.line = failure.line;
            copy.column = failure.column;
        }
        if constexpr (requires { failure.tree; }) {
            copy.tree = failure.tree;
        }
        copy.format = this;
        copy.profile = &chosen;
        return copy;
    }

    // Each call decodes its own side again, from the struct's defaults.
    template <class Options>
    std::expected<Options, mux::error> decode_options(bq::doc const& settings) const {
        constexpr auto options_fieldset = fieldset_of(type_tag<Options>());
        Options options{};
        for (auto const& [key, value] : settings.children()) {
            if (!options_fieldset.decode(key, value, options)) {
                return std::unexpected(setting_error(errc::invalid_setting, key, value));
            }
        }
        return options;
    }

    template <class Options, class Fieldset>
    static bool decodes(Fieldset const& options_fieldset, std::string_view key,
                        bq::doc const& value) {
        Options options{};
        return options_fieldset.decode(key, value, options).has_value();
    }

    mux::error payload_error(bq::doc const& settings) const {
        auto setting = std::make_shared<bq::doc>();
        auto& copied = setting->children().emplace_back(std::string(name()), bq::doc()).second;
        copied.payload() = settings.payload();
        return setting_failure(errc::invalid_setting, copied, std::move(setting));
    }

    // A copy `{<format>: {<key>: <value>}}` that outlives the Settings.
    mux::error setting_error(errc code, std::string_view key, bq::doc const& value) const {
        auto setting = std::make_shared<bq::doc>();
        auto& entries = setting->children().emplace_back(std::string(name()), bq::doc()).second;
        auto const& copied = entries.children().emplace_back(std::string(key), value).second;
        return setting_failure(code, copied, std::move(setting));
    }

    mux::error setting_failure(errc code, bq::doc const& copied,
                               std::shared_ptr<bq::doc const> setting) const {
        mux::error failure{{code, 0}};
        failure.tree = &copied;
        failure.format = this;
        failure.setting = std::move(setting);
        return failure;
    }

    // `bq::pmr::doc` reads with the allocator of `root`, so the move copies nothing.
    template <class Tree>
    std::expected<void, mux::error>
    read_static(typename requests_for<Tree>::read const& request) const {
        auto const options = decode_options<typename format_type::read_options>(request.settings);
        if (!options) {
            return std::unexpected(options.error());
        }
        return with_tag(request.profile, [&](auto tag) -> std::expected<void, mux::error> {
            auto read_input = [&](auto const& input) {
                if constexpr (requests_for<Tree>::is_pmr) {
                    return StaticFormat.template read<Tree>(input, tag, *options,
                                                            request.root.get_allocator());
                } else {
                    return StaticFormat.template read<Tree>(input, tag, *options);
                }
            };
            auto result = [&] {
                if constexpr (format_type::is_text) {
                    return read_input(std::get<std::string_view>(request.input));
                } else {
                    return read_input(std::get<std::span<std::byte const>>(request.input));
                }
            }();
            if (!result) {
                return std::unexpected(copy_error(result.error(), request.profile));
            }
            request.root = std::move(*result);
            return {};
        });
    }

    // The static `streambuf&` write, so its sink is the only buffer.
    template <class Request>
    std::expected<void, mux::error> write_streambuf(Request const& request,
                                                    std::streambuf& output) const {
        auto const options = decode_options<typename format_type::write_options>(request.settings);
        if (!options) {
            return std::unexpected(options.error());
        }
        return with_tag(request.profile, [&](auto tag) -> std::expected<void, mux::error> {
            auto const written = StaticFormat.write(request.tree, output, tag, *options);
            if (!written) {
                return std::unexpected(copy_error(written.error(), request.profile));
            }
            return {};
        });
    }

    std::array<profile, tags::size> profiles_ =
        make_profiles(std::make_index_sequence<tags::size>());
    std::array<profile_base const*, tags::size> profile_pointers_ =
        make_pointers(std::make_index_sequence<tags::size>());
};

template <auto const& StaticFormat>
std::expected<void, mux::error>
adapter<StaticFormat>::check_settings(bq::doc const& settings) const {
    if (!settings.payload().empty()) {
        return std::unexpected(payload_error(settings));
    }
    constexpr auto read_fieldset = fieldset_of(type_tag<typename format_type::read_options>());
    constexpr auto write_fieldset = fieldset_of(type_tag<typename format_type::write_options>());
    for (auto const& [key, value] : settings.children()) {
        bool const in_read = read_fieldset.contains(key);
        bool const in_write = write_fieldset.contains(key);
        if (!in_read && !in_write) {
            return std::unexpected(setting_error(errc::unknown_setting, key, value));
        }
        if (&settings.children().equal_range(key).begin()->second != &value ||
            (in_read && !decodes<typename format_type::read_options>(read_fieldset, key, value)) ||
            (in_write &&
             !decodes<typename format_type::write_options>(write_fieldset, key, value))) {
            return std::unexpected(setting_error(errc::invalid_setting, key, value));
        }
    }
    return {};
}

template <auto const& StaticFormat>
std::expected<void, mux::error> adapter<StaticFormat>::read(read_request const& request) const {
    return read_static<bq::doc>(request);
}

template <auto const& StaticFormat>
std::expected<void, mux::error> adapter<StaticFormat>::write(write_request const& request,
                                                             text_sink& sink) const {
    assert(format_type::is_text);
    return write_streambuf(request, sink.streambuf());
}

template <auto const& StaticFormat>
std::expected<void, mux::error> adapter<StaticFormat>::write(write_request const& request,
                                                             bytes_sink& sink) const {
    assert(!format_type::is_text);
    return write_streambuf(request, sink.streambuf());
}

template <auto const& StaticFormat>
std::expected<void, mux::error>
adapter<StaticFormat>::read_pmr(pmr_read_request const& request) const {
    return read_static<bq::pmr::doc>(request);
}

template <auto const& StaticFormat>
std::expected<void, mux::error> adapter<StaticFormat>::write_pmr(pmr_write_request const& request,
                                                                 text_sink& sink) const {
    assert(format_type::is_text);
    return write_streambuf(request, sink.streambuf());
}

template <auto const& StaticFormat>
std::expected<void, mux::error> adapter<StaticFormat>::write_pmr(pmr_write_request const& request,
                                                                 bytes_sink& sink) const {
    assert(!format_type::is_text);
    return write_streambuf(request, sink.streambuf());
}

} // namespace bq::format::mux

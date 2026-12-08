#pragma once

#include <bq/detail/binary.hpp>
#include <bq/doc.hpp>
#include <bq/format/bqd/mux.hpp>
#include <bq/format/bqz/mux.hpp>
#include <bq/format/bson/mux.hpp>
#include <bq/format/cbor/mux.hpp>
#include <bq/format/csv/mux.hpp>
#include <bq/format/error.hpp>
#include <bq/format/json/mux.hpp>
#include <bq/format/msgpack/mux.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml/mux.hpp>
#include <bq/format/ubjson/mux.hpp>
#include <bq/format/ue_ini/mux.hpp>
#include <bq/format/xml/mux.hpp>
#include <bq/format/yaml/mux.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <ios>
#include <iosfwd>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <span>
#include <streambuf>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bq::format::mux {

enum class errc {
    unknown_format = 1,
    unknown_profile,
    profile_mismatch,
    undetected_format,
    unknown_setting,
    invalid_setting,
    unsupported_tree
};

// ADR 0047: Multiplexer codes map to no `bq::format::errc` condition.
constexpr error_info describe(errc code) noexcept {
    switch (code) {
    case errc::unknown_format:
        return {"unknown format"};
    case errc::unknown_profile:
        return {"unknown profile"};
    case errc::profile_mismatch:
        return {"profile belongs to another format"};
    case errc::undetected_format:
        return {"format not detected"};
    case errc::unknown_setting:
        return {"unknown setting"};
    case errc::invalid_setting:
        return {"invalid setting"};
    case errc::unsupported_tree:
        return {"unsupported tree type"};
    }
    return {};
}

std::error_category const& category(errc) noexcept;

using bq::format::make_error_code;

class base;
class profile_base;

struct error : format::error {
    std::size_t line = 0;
    std::size_t column = 0;
    void const* tree = nullptr;
    base const* format = nullptr;
    // For `profile_mismatch` only, the given Profile belongs to another Format than `format`.
    profile_base const* profile = nullptr;
    std::string name{};
    std::shared_ptr<bq::doc const> setting{};
};

class profile_base {
public:
    virtual ~profile_base() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual base const& format() const noexcept = 0;
};

enum class data_kind { text, bytes };

struct read_request {
    std::variant<std::string_view, std::span<std::byte const>> input;
    profile_base const& profile;
    bq::doc const& settings;
    bq::doc& root;
};

struct write_request {
    bq::doc const& tree;
    profile_base const& profile;
    bq::doc const& settings;
};

// ADR 0062: `root` already holds the caller's allocator.
struct pmr_read_request {
    std::variant<std::string_view, std::span<std::byte const>> input;
    profile_base const& profile;
    bq::doc const& settings;
    bq::pmr::doc& root;
};

struct pmr_write_request {
    bq::pmr::doc const& tree;
    profile_base const& profile;
    bq::doc const& settings;
};

// ADR 0062: `Tree` is only `bq::doc` or `bq::pmr::doc`.
template <class Tree>
struct requests_for;

template <>
struct requests_for<bq::doc> {
    static constexpr bool is_pmr = false;
    using read = read_request;
    using write = write_request;
};

template <>
struct requests_for<bq::pmr::doc> {
    static constexpr bool is_pmr = true;
    using read = pmr_read_request;
    using write = pmr_write_request;
};

class text_sink final {
public:
    explicit text_sink(std::streambuf& buffer) noexcept : buffer_(buffer) {}

    std::streambuf& streambuf() noexcept { return buffer_; }

    bool put(std::string_view text) {
        auto const size = static_cast<std::streamsize>(text.size());
        return buffer_.sputn(text.data(), size) == size;
    }

private:
    std::streambuf& buffer_;
};

class bytes_sink final {
public:
    explicit bytes_sink(std::streambuf& buffer) noexcept : buffer_(buffer) {}

    std::streambuf& streambuf() noexcept { return buffer_; }

    bool put(std::span<std::byte const> bytes) {
        auto const size = static_cast<std::streamsize>(bytes.size());
        return buffer_.sputn(reinterpret_cast<char const*>(bytes.data()), size) == size;
    }

private:
    std::streambuf& buffer_;
};

// ADR 0062: a new virtual comes only with a default body, so a derived user class stays correct.
// Spec section 12, notes for backend authors:
// - A parallel backend takes its helper threads from `bq::current_executor()`, read once per call
//   (ADR 0068), and runs them through `bq::detail::parallel_call`. Its own `threads` option,
//   default 1, is the most threads a call may use. No key is shared between Formats.
// - A parallel reader gets one whole-input view that lives until the call returns. Each worker
//   builds its own Sub-documents; the backend moves them into `root`. The first error by position
//   wins; worker exceptions return through `std::exception_ptr`.
// - A parallel writer writes per-worker strings and appends them in order to the sink through
//   `put_run`.
// - A parallel backend always reads a `pmr` Tree serially (ADR 0062) when its workers build
//   Sub-documents. A backend whose helpers never touch the Tree (bqz) may use them for a `pmr` Tree.
class base {
public:
    virtual ~base() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual std::span<std::string_view const> extensions() const noexcept = 0;
    // ADR 0046: the first Profile is the default.
    virtual std::span<profile_base const* const> profiles() const noexcept = 0;
    virtual data_kind kind() const noexcept = 0;
    // ADR 0051: `settings` is this Format's Sub-document; called before any I/O.
    virtual std::expected<void, mux::error> check_settings(bq::doc const& settings) const;
    virtual std::expected<void, mux::error> read(read_request const& request) const = 0;
    virtual std::expected<void, mux::error> write(write_request const& request,
                                                  text_sink& sink) const = 0;
    virtual std::expected<void, mux::error> write(write_request const& request,
                                                  bytes_sink& sink) const = 0;
    // ADR 0062: new names, so a user override of `read` or `write` hides none of them.
    virtual std::expected<void, mux::error> read_pmr(pmr_read_request const& request) const;
    virtual std::expected<void, mux::error> write_pmr(pmr_write_request const& request,
                                                      text_sink& sink) const;
    virtual std::expected<void, mux::error> write_pmr(pmr_write_request const& request,
                                                      bytes_sink& sink) const;
};

inline std::expected<void, mux::error> base::check_settings(bq::doc const&) const {
    return {};
}

namespace detail {

inline std::expected<void, mux::error> unsupported_tree(base const& format) {
    mux::error failure{{errc::unsupported_tree, 0}};
    failure.format = &format;
    return std::unexpected(std::move(failure));
}

} // namespace detail

inline std::expected<void, mux::error> base::read_pmr(pmr_read_request const&) const {
    return detail::unsupported_tree(*this);
}

inline std::expected<void, mux::error> base::write_pmr(pmr_write_request const&, text_sink&) const {
    return detail::unsupported_tree(*this);
}

inline std::expected<void, mux::error> base::write_pmr(pmr_write_request const&,
                                                       bytes_sink&) const {
    return detail::unsupported_tree(*this);
}

} // namespace bq::format::mux

namespace bq::format {

// ADR 0057: a Format name; no string converts implicitly.
struct format_id {
    constexpr explicit format_id(std::string_view format_name) noexcept : name(format_name) {}

    std::string_view name;

    friend constexpr bool operator==(format_id, format_id) noexcept = default;
};

// ADR 0057: a Profile name; no string converts implicitly.
struct profile_id {
    constexpr explicit profile_id(std::string_view profile_name) noexcept : name(profile_name) {}

    std::string_view name;

    friend constexpr bool operator==(profile_id, profile_id) noexcept = default;
};

namespace id {
inline constexpr format_id detect{std::string_view()};
inline constexpr format_id bqd{std::string_view("bqd")};
inline constexpr format_id bqz{std::string_view("bqz")};
inline constexpr format_id json{std::string_view("json")};
inline constexpr format_id yaml{std::string_view("yaml")};
inline constexpr format_id toml{std::string_view("toml")};
inline constexpr format_id ue_ini{std::string_view("ue_ini")};
inline constexpr format_id xml{std::string_view("xml")};
inline constexpr format_id cbor{std::string_view("cbor")};
inline constexpr format_id msgpack{std::string_view("msgpack")};
inline constexpr format_id bson{std::string_view("bson")};
inline constexpr format_id ubjson{std::string_view("ubjson")};
inline constexpr format_id csv{std::string_view("csv")};
} // namespace id

namespace registry {

// ADR 0058: an immutable value; it never sees a later `add`.
class registry_t {
public:
    auto begin() const noexcept { return formats_->begin(); }
    auto end() const noexcept { return formats_->end(); }
    std::size_t size() const noexcept { return formats_->size(); }

    mux::base const* find(format_id id) const noexcept;

    // ADR 0053: the last extension of `file.filename()`, ASCII case-insensitive; a later Format
    // wins. Null for no extension (`.json` has none) or no match.
    mux::base const* detect(std::filesystem::path const& file) const;

private:
    using list = std::vector<mux::base const*>;

    explicit registry_t(std::shared_ptr<list const> formats) noexcept
        : formats_(std::move(formats)) {}

    friend registry_t get() noexcept;

    std::shared_ptr<list const> formats_;
};

registry_t get() noexcept;

// ADR 0046: adds `format` last, or replaces the Format with the same name; `format` lives until
// the program ends.
void add(mux::base const& format);

} // namespace registry

// ADR 0051: makes a caller-owned Document this thread's innermost Settings until destroyed.
class scoped_settings {
public:
    explicit scoped_settings(bq::doc const& settings) noexcept;
    scoped_settings(bq::doc&&) = delete;
    scoped_settings(scoped_settings const&) = delete;
    scoped_settings& operator=(scoped_settings const&) = delete;
    ~scoped_settings();

private:
    bq::doc const* previous_;
};

// ADR 0051: copies `settings` and swaps it in atomically. The default starts empty.
void set_default_settings(bq::doc settings);

// ADR 0051: the innermost scope on this thread (non-owning), else the process default.
std::shared_ptr<bq::doc const> current_settings();

class exception : public std::system_error {
public:
    explicit exception(mux::error failure);

    mux::error const& error() const noexcept { return state_->failure; }
    char const* what() const noexcept override { return state_->message.c_str(); }

private:
    struct state {
        std::string message;
        mux::error failure;
    };

    std::shared_ptr<state const> state_;
};

} // namespace bq::format

namespace bq::format::mux {

// ADR 0048: content, never a file name; an array (a string literal) is not a Source.
template <class R>
concept byte_source = std::ranges::contiguous_range<R> && std::ranges::sized_range<R> &&
                      !std::is_array_v<std::remove_cvref_t<R>> &&
                      (std::same_as<std::ranges::range_value_t<R>, std::byte> ||
                       std::same_as<std::ranges::range_value_t<R>, char> ||
                       std::same_as<std::ranges::range_value_t<R>, unsigned char> ||
                       std::same_as<std::ranges::range_value_t<R>, signed char>);

template <class C>
concept byte_sink =
    byte_source<C> && requires(C& sink, std::ranges::range_value_t<C> const* first) {
        sink.insert(sink.end(), first, first);
    };

namespace detail {

template <class A>
concept allocator_arg = std::convertible_to<A const&, std::pmr::polymorphic_allocator<>>;

template <class Tag>
concept profile_tag = std::is_class_v<Tag> && requires {
    { &Tag::name } -> std::same_as<std::string_view const*>;
};

// ADR 0057: a Format argument is a `format_id` or a `base const&`.
class format_arg {
public:
    constexpr format_arg(format_id id) noexcept : id_(id) {}
    constexpr format_arg(base const& format) noexcept : format_(&format) {}

    base const* format() const noexcept { return format_; }
    format_id id() const noexcept { return id_; }

private:
    base const* format_ = nullptr;
    format_id id_ = id::detect;
};

// ADR 0057: a Profile argument is empty (the default), a tag, a `profile_id` or a `profile_base`.
class profile_arg {
public:
    constexpr profile_arg() noexcept = default;
    constexpr profile_arg(profile_id id) noexcept : name_(id.name) {}
    template <profile_tag Tag>
    constexpr profile_arg(Tag const&) noexcept : name_(Tag::name) {}
    constexpr profile_arg(profile_base const& profile) noexcept : profile_(&profile) {}

    profile_base const* profile() const noexcept { return profile_; }
    std::string_view name() const noexcept { return name_; }

private:
    profile_base const* profile_ = nullptr;
    std::string_view name_;
};

template <byte_sink C>
class container_streambuf final : public std::streambuf {
public:
    explicit container_streambuf(C& sink) noexcept : sink_(sink) {}

protected:
    std::streamsize xsputn(char const* text, std::streamsize count) override {
        append(text, static_cast<std::size_t>(count));
        return count;
    }

    int_type overflow(int_type character) override {
        if (traits_type::eq_int_type(character, traits_type::eof())) {
            return traits_type::not_eof(character);
        }
        char const one = traits_type::to_char_type(character);
        append(&one, 1);
        return character;
    }

private:
    using value_type = std::ranges::range_value_t<C>;

    void append(char const* text, std::size_t count) {
        if constexpr (std::same_as<value_type, signed char>) {
            auto const values = std::span(text, count) | std::views::transform([](char value) {
                                    return static_cast<signed char>(value);
                                });
            sink_.insert(sink_.end(), values.begin(), values.end());
        } else {
            auto const* first = reinterpret_cast<value_type const*>(text);
            sink_.insert(sink_.end(), first, first + count);
        }
    }

    C& sink_;
};

} // namespace detail

#if __cplusplus > 202302L && defined(__cpp_deleted_function) && __cpp_deleted_function >= 202403L
#define BQ_MUX_DELETED(reason) delete (reason)
#else
#define BQ_MUX_DELETED(reason) delete
#endif

// ADR 0054: the type of `bq::mux` and, for `bq::pmr::doc` (ADR 0062), of `bq::pmr::mux`.
// Stateless; every call throws `bq::format::exception`.
template <class Tree>
class basic_frontend {
    static constexpr bool is_pmr = requests_for<Tree>::is_pmr;

public:
    using format_arg = detail::format_arg;
    using profile_arg = detail::profile_arg;
    // ADR 0044: the allocator is always last; without it, the default resource is used. It is a
    // template parameter, so `{}` selects a Profile, not an allocator.
    using allocator_type = std::pmr::polymorphic_allocator<>;

    // ADR 0048: only a `std::filesystem::path` names a file; no string converts to one here.
    template <std::same_as<std::filesystem::path> Path>
    Tree read(Path const& source, format_arg format = id::detect, profile_arg profile = {}) const {
        return read_path(source, format, profile, nullptr, Tree());
    }

    template <std::same_as<std::filesystem::path> Path>
    Tree read(Path const& source, format_arg format, profile_arg profile,
              bq::doc const& settings) const {
        return read_path(source, format, profile, &settings, Tree());
    }

    template <std::same_as<std::filesystem::path> Path, detail::allocator_arg A>
    Tree read(Path const& source, A const& allocator) const
        requires is_pmr
    {
        return read_path(source, id::detect, {}, nullptr, Tree(allocator_type(allocator)));
    }

    template <std::same_as<std::filesystem::path> Path, detail::allocator_arg A>
    Tree read(Path const& source, format_arg format, A const& allocator) const
        requires is_pmr
    {
        return read_path(source, format, {}, nullptr, Tree(allocator_type(allocator)));
    }

    template <std::same_as<std::filesystem::path> Path, detail::allocator_arg A>
    Tree read(Path const& source, format_arg format, profile_arg profile, A const& allocator) const
        requires is_pmr
    {
        return read_path(source, format, profile, nullptr, Tree(allocator_type(allocator)));
    }

    template <std::same_as<std::filesystem::path> Path, detail::allocator_arg A>
    Tree read(Path const& source, format_arg format, profile_arg profile, bq::doc const& settings,
              A const& allocator) const
        requires is_pmr
    {
        return read_path(source, format, profile, &settings, Tree(allocator_type(allocator)));
    }

    Tree read(std::istream& source, format_arg format, profile_arg profile = {}) const {
        return read_istream(source, format, profile, nullptr, Tree());
    }

    Tree read(std::istream& source, format_arg format, profile_arg profile,
              bq::doc const& settings) const {
        return read_istream(source, format, profile, &settings, Tree());
    }

    template <detail::allocator_arg A>
    Tree read(std::istream& source, format_arg format, A const& allocator) const
        requires is_pmr
    {
        return read_istream(source, format, {}, nullptr, Tree(allocator_type(allocator)));
    }

    template <detail::allocator_arg A>
    Tree read(std::istream& source, format_arg format, profile_arg profile,
              A const& allocator) const
        requires is_pmr
    {
        return read_istream(source, format, profile, nullptr, Tree(allocator_type(allocator)));
    }

    template <detail::allocator_arg A>
    Tree read(std::istream& source, format_arg format, profile_arg profile, bq::doc const& settings,
              A const& allocator) const
        requires is_pmr
    {
        return read_istream(source, format, profile, &settings, Tree(allocator_type(allocator)));
    }

    Tree read(std::streambuf& source, format_arg format, profile_arg profile = {}) const {
        return read_streambuf(source, format, profile, nullptr, Tree());
    }

    Tree read(std::streambuf& source, format_arg format, profile_arg profile,
              bq::doc const& settings) const {
        return read_streambuf(source, format, profile, &settings, Tree());
    }

    template <detail::allocator_arg A>
    Tree read(std::streambuf& source, format_arg format, A const& allocator) const
        requires is_pmr
    {
        return read_streambuf(source, format, {}, nullptr, Tree(allocator_type(allocator)));
    }

    template <detail::allocator_arg A>
    Tree read(std::streambuf& source, format_arg format, profile_arg profile,
              A const& allocator) const
        requires is_pmr
    {
        return read_streambuf(source, format, profile, nullptr, Tree(allocator_type(allocator)));
    }

    template <detail::allocator_arg A>
    Tree read(std::streambuf& source, format_arg format, profile_arg profile,
              bq::doc const& settings, A const& allocator) const
        requires is_pmr
    {
        return read_streambuf(source, format, profile, &settings, Tree(allocator_type(allocator)));
    }

    template <byte_source R>
    Tree read(R const& source, format_arg format, profile_arg profile = {}) const {
        return read_bytes(bq::detail::byte_span(source), format, profile, nullptr, Tree());
    }

    template <byte_source R>
    Tree read(R const& source, format_arg format, profile_arg profile,
              bq::doc const& settings) const {
        return read_bytes(bq::detail::byte_span(source), format, profile, &settings, Tree());
    }

    template <byte_source R, detail::allocator_arg A>
    Tree read(R const& source, format_arg format, A const& allocator) const
        requires is_pmr
    {
        return read_bytes(bq::detail::byte_span(source), format, {}, nullptr,
                          Tree(allocator_type(allocator)));
    }

    template <byte_source R, detail::allocator_arg A>
    Tree read(R const& source, format_arg format, profile_arg profile, A const& allocator) const
        requires is_pmr
    {
        return read_bytes(bq::detail::byte_span(source), format, profile, nullptr,
                          Tree(allocator_type(allocator)));
    }

    template <byte_source R, detail::allocator_arg A>
    Tree read(R const& source, format_arg format, profile_arg profile, bq::doc const& settings,
              A const& allocator) const
        requires is_pmr
    {
        return read_bytes(bq::detail::byte_span(source), format, profile, &settings,
                          Tree(allocator_type(allocator)));
    }

    // ADR 0048: content is `"..."sv`; a file is `std::filesystem::path("...")`.
    template <class... Rest>
    Tree read(char const*, Rest&&...) const =
        BQ_MUX_DELETED("a string literal is ambiguous: write \"...\"sv for content or "
                       "std::filesystem::path(\"...\") for a file");

    // ADR 0048: truncates and writes in place, after the checks of ADR 0051.
    template <std::same_as<std::filesystem::path> Path>
    void write(Tree const& tree, Path const& sink, format_arg format = id::detect,
               profile_arg profile = {}) const {
        write_path(tree, sink, format, profile, nullptr);
    }

    template <std::same_as<std::filesystem::path> Path>
    void write(Tree const& tree, Path const& sink, format_arg format, profile_arg profile,
               bq::doc const& settings) const {
        write_path(tree, sink, format, profile, &settings);
    }

    void write(Tree const& tree, std::ostream& sink, format_arg format,
               profile_arg profile = {}) const {
        write_ostream(tree, sink, format, profile, nullptr);
    }

    void write(Tree const& tree, std::ostream& sink, format_arg format, profile_arg profile,
               bq::doc const& settings) const {
        write_ostream(tree, sink, format, profile, &settings);
    }

    void write(Tree const& tree, std::streambuf& sink, format_arg format,
               profile_arg profile = {}) const {
        write_streambuf(tree, sink, format, profile, nullptr);
    }

    void write(Tree const& tree, std::streambuf& sink, format_arg format, profile_arg profile,
               bq::doc const& settings) const {
        write_streambuf(tree, sink, format, profile, &settings);
    }

    // ADR 0048: appends; the container is not cleared.
    template <byte_sink C>
    void write(Tree const& tree, C& sink, format_arg format, profile_arg profile = {}) const {
        detail::container_streambuf<C> buffer(sink);
        write_streambuf(tree, buffer, format, profile, nullptr);
    }

    template <byte_sink C>
    void write(Tree const& tree, C& sink, format_arg format, profile_arg profile,
               bq::doc const& settings) const {
        detail::container_streambuf<C> buffer(sink);
        write_streambuf(tree, buffer, format, profile, &settings);
    }

    template <byte_sink C = std::string>
    C write(Tree const& tree, format_arg format, profile_arg profile = {}) const {
        C sink{};
        write(tree, sink, format, profile);
        return sink;
    }

    template <byte_sink C = std::string>
    C write(Tree const& tree, format_arg format, profile_arg profile,
            bq::doc const& settings) const {
        C sink{};
        write(tree, sink, format, profile, settings);
        return sink;
    }

    // ADR 0048: a file is `std::filesystem::path("...")`; a Format is `bq::format::id::...`.
    template <class... Rest>
    void write(Tree const&, char const*, Rest&&...) const = BQ_MUX_DELETED(
        "a string literal is ambiguous: write std::filesystem::path(\"...\") for a file or "
        "bq::format::id::... for a Format");

private:
    // ADR 0051: `settings` null is `current_settings()`. `root` is empty and holds the allocator.
    Tree read_path(std::filesystem::path const& source, format_arg format, profile_arg profile,
                   bq::doc const* settings, Tree root) const;
    Tree read_bytes(std::span<std::byte const> source, format_arg format, profile_arg profile,
                    bq::doc const* settings, Tree root) const;
    Tree read_istream(std::istream& source, format_arg format, profile_arg profile,
                      bq::doc const* settings, Tree root) const;
    Tree read_streambuf(std::streambuf& source, format_arg format, profile_arg profile,
                        bq::doc const* settings, Tree root) const;
    void write_path(Tree const& tree, std::filesystem::path const& sink, format_arg format,
                    profile_arg profile, bq::doc const* settings) const;
    void write_streambuf(Tree const& tree, std::streambuf& sink, format_arg format,
                         profile_arg profile, bq::doc const* settings) const;
    void write_ostream(Tree const& tree, std::ostream& sink, format_arg format, profile_arg profile,
                       bq::doc const* settings) const;
};

extern template class basic_frontend<bq::doc>;
extern template class basic_frontend<bq::pmr::doc>;

using frontend = basic_frontend<bq::doc>;

#undef BQ_MUX_DELETED

} // namespace bq::format::mux

namespace bq {

inline constexpr format::mux::frontend mux{};

} // namespace bq

namespace bq::pmr {

inline constexpr format::mux::basic_frontend<bq::pmr::doc> mux{};

} // namespace bq::pmr

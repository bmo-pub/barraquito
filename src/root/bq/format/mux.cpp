#include <bq/format.hpp>
#include <bq/format/detail/stream_buffer.hpp>
#include <bq/format/detail/stream_state.hpp>
#include <bq/mapped_file.hpp>

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <istream>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>

namespace bq::format {
namespace {

bool is_io_failure(std::error_code const& code) noexcept {
    return code.category() == std::system_category() || code.category() == std::generic_category();
}

void append_location(std::string& message, mux::error const& failure) {
    if (failure.line != 0) {
        message += std::format(":{}:{}", failure.line, failure.column);
        return;
    }
    message += std::format(": offset {}", failure.offset);
}

void append_names(std::string& message, mux::error const& failure) {
    if (failure.format == nullptr && failure.profile == nullptr) {
        return;
    }
    message += " (";
    if (failure.format != nullptr) {
        message += failure.format->name();
    }
    if (failure.profile != nullptr) {
        message += failure.format != nullptr ? ", " : "";
        if (&failure.profile->format() != failure.format) {
            message += failure.profile->format().name();
            message += "::";
        }
        message += failure.profile->name();
    }
    message += ')';
}

bool is_settings_failure(mux::error const& failure) noexcept {
    return failure.setting != nullptr && (failure.code == mux::errc::unknown_setting ||
                                          failure.code == mux::errc::invalid_setting);
}

void append_setting(std::string& message, bq::doc const& setting) {
    message += ": setting ";
    if (setting.children().empty()) {
        return;
    }
    auto const& [format_name, keys] = *setting.children().begin();
    message += format_name;
    if (!keys.children().empty()) {
        message += '.';
        message += keys.children().begin()->first;
    }
}

std::string describe_failure(mux::error const& failure) {
    std::string message = failure.name.empty() ? std::string("<input>") : failure.name;
    bool const format_failure =
        failure.code.category() != mux::category(mux::errc{}) && !is_io_failure(failure.code);
    if (format_failure) {
        append_location(message, failure);
    } else if (is_settings_failure(failure)) {
        append_setting(message, *failure.setting);
    }
    message += ": ";
    message += failure.code.message();
    append_names(message, failure);
    return message;
}

} // namespace

std::error_category const& mux::category(errc) noexcept {
    static format::detail::error_category<errc> const instance("bq.mux");
    return instance;
}

exception::exception(mux::error failure)
    : std::system_error(failure.code),
      state_(std::make_shared<state const>(state{describe_failure(failure), std::move(failure)})) {
}

} // namespace bq::format

namespace bq::format::mux {
namespace {

using settings_pointer = std::shared_ptr<bq::doc const>;

struct call {
    settings_pointer settings;
    base const& format;
    profile_base const& profile;
    bq::doc const& sub_document;
};

[[noreturn]] void fail(mux::error failure) {
    throw format::exception(std::move(failure));
}

[[noreturn]] void fail(errc code, base const* format = nullptr) {
    mux::error failure{{code, 0}};
    failure.format = format;
    fail(std::move(failure));
}

[[noreturn]] void fail(mux::error failure, call const& chosen) {
    if (failure.format == nullptr) {
        failure.format = &chosen.format;
    }
    if (failure.profile == nullptr) {
        failure.profile = &chosen.profile;
    }
    fail(std::move(failure));
}

// The Win32 codes are ones that the MSVC `system_category()` maps to `std::errc::io_error`.
#if defined(_WIN32)
constexpr int win32_error_write_fault = 29;
constexpr int win32_error_read_fault = 30;
constexpr int system_read_error = win32_error_read_fault;
constexpr int system_write_error = win32_error_write_fault;
#else
constexpr int system_read_error = EIO;
constexpr int system_write_error = EIO;
#endif

void clear_system_error() noexcept {
    errno = 0;
#if defined(_WIN32)
    _doserrno = 0;
#endif
}

bool is_read_failure(int system_code) noexcept {
#if defined(_WIN32)
    return system_code != 0;
#else
    return system_code != 0 && system_code != EINTR;
#endif
}

int last_system_error() noexcept {
#if defined(_WIN32)
    return static_cast<int>(_doserrno);
#else
    return errno;
#endif
}

// ADR 0047: an operating-system code as it is, else `io_error`.
std::error_code io_error(int system_code, int fallback) noexcept {
    return {system_code != 0 ? system_code : fallback, std::system_category()};
}

[[noreturn]] void fail_read(std::size_t offset, call const& chosen, int system_code = 0) {
    fail(mux::error{{io_error(system_code, system_read_error), offset}}, chosen);
}

[[noreturn]] void fail_write(std::size_t offset, call const& chosen, int system_code = 0) {
    fail(mux::error{{io_error(system_code, system_write_error), offset}}, chosen);
}

// ADR 0051: read once at entry and held until the call returns.
settings_pointer choose_settings(bq::doc const* settings) {
    if (settings != nullptr) {
        return settings_pointer(settings_pointer(), settings);
    }
    return current_settings();
}

base const& resolve_format(detail::format_arg format, registry::registry_t const& registry,
                           std::filesystem::path const* file) {
    if (format.format() != nullptr) {
        return *format.format();
    }
    if (format.id() == id::detect) {
        auto const* detected = file != nullptr ? registry.detect(*file) : nullptr;
        if (detected == nullptr) {
            fail(errc::undetected_format);
        }
        return *detected;
    }
    auto const* found = registry.find(format.id());
    if (found == nullptr) {
        fail(errc::unknown_format);
    }
    return *found;
}

profile_base const& resolve_profile(base const& format, detail::profile_arg profile) {
    if (profile.profile() != nullptr) {
        if (&profile.profile()->format() != &format) {
            mux::error failure{{errc::profile_mismatch, 0}};
            failure.format = &format;
            failure.profile = profile.profile();
            fail(std::move(failure));
        }
        return *profile.profile();
    }
    auto const profiles = format.profiles();
    for (auto const* candidate : profiles) {
        if (profile.name().empty() || candidate->name() == profile.name()) {
            return *candidate;
        }
    }
    fail(errc::unknown_profile, &format);
}

bq::doc const& sub_document(bq::doc const& settings, std::string_view format_name) {
    static bq::doc const no_settings;
    auto const found = settings.children().find(format_name);
    return found == settings.children().end() ? no_settings : found->second;
}

call prepare(detail::format_arg format, detail::profile_arg profile,
             bq::doc const* explicit_settings, std::filesystem::path const* file = nullptr) {
    auto settings = choose_settings(explicit_settings);
    auto const formats = registry::get();
    auto const& chosen_format = resolve_format(format, formats, file);
    auto const& chosen_profile = resolve_profile(chosen_format, profile);
    call const chosen{settings, chosen_format, chosen_profile,
                      sub_document(*settings, chosen_format.name())};
    if (auto checked = chosen_format.check_settings(chosen.sub_document); !checked) {
        fail(std::move(checked).error(), chosen);
    }
    return chosen;
}

std::expected<void, mux::error> dispatch(call const& chosen, read_request const& request) {
    return chosen.format.read(request);
}

std::expected<void, mux::error> dispatch(call const& chosen, pmr_read_request const& request) {
    return chosen.format.read_pmr(request);
}

template <class Sink>
std::expected<void, mux::error> dispatch(call const& chosen, write_request const& request,
                                         Sink& sink) {
    return chosen.format.write(request, sink);
}

template <class Sink>
std::expected<void, mux::error> dispatch(call const& chosen, pmr_write_request const& request,
                                         Sink& sink) {
    return chosen.format.write_pmr(request, sink);
}

template <class Tree>
Tree read_view(call const& chosen, std::span<std::byte const> bytes, Tree root) {
    using request = requests_for<Tree>::read;
    auto const input = chosen.format.kind() == data_kind::text
                           ? decltype(request::input)(std::string_view(
                                 reinterpret_cast<char const*>(bytes.data()), bytes.size()))
                           : decltype(request::input)(bytes);
    if (auto read = dispatch(chosen, request{input, chosen.profile, chosen.sub_document, root});
        !read) {
        fail(std::move(read).error(), chosen);
    }
    return root;
}

void open_file(std::filebuf& file, std::filesystem::path const& name, std::ios_base::openmode mode,
               call const& chosen) {
    clear_system_error();
    if (file.open(name, mode | std::ios_base::binary) == nullptr) {
        int const code = last_system_error();
        if (mode & std::ios_base::out) {
            fail_write(0, chosen, code);
        }
        fail_read(0, chosen, code);
    }
}

// ADR 0048: a regular file of 1 MiB or more is mapped; smaller files are read.
bool is_large_regular_file(std::filesystem::path const& file) noexcept {
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::status(file, error))) {
        return false;
    }
    auto const size = std::filesystem::file_size(file, error);
    return !error && size >= format::detail::large_input_bytes;
}

void read_file_to_end(std::filebuf& file, format::detail::stream_buffer& buffer,
                      call const& chosen) {
    clear_system_error();
    try {
        buffer.read_to_end(file);
    } catch (std::ios_base::failure const& failure) {
        auto const code = is_io_failure(failure.code()) ? failure.code().value() : 0;
        fail_read(buffer.size(), chosen, code != 0 ? code : last_system_error());
    }
    if (int const code = last_system_error(); is_read_failure(code)) {
        fail_read(buffer.size(), chosen, code);
    }
}

// ADR 0048: a path names the failures of its Source or Sink from the open on.
template <class Call>
auto with_name(std::filesystem::path const& name, Call&& call) {
    try {
        return call();
    } catch (format::exception const& failure) {
        if (!failure.error().name.empty()) {
            throw;
        }
        auto named = failure.error();
        auto const text = name.u8string();
        named.name.assign(reinterpret_cast<char const*>(text.data()), text.size());
        throw format::exception(std::move(named));
    }
}

template <class Tree>
std::expected<void, mux::error> write_by_kind(call const& chosen, Tree const& tree,
                                              std::streambuf& output) {
    typename requests_for<Tree>::write const request{tree, chosen.profile, chosen.sub_document};
    if (chosen.format.kind() == data_kind::text) {
        text_sink sink(output);
        return dispatch(chosen, request, sink);
    }
    bytes_sink sink(output);
    return dispatch(chosen, request, sink);
}

} // namespace

template <class Tree>
Tree basic_frontend<Tree>::read_path(std::filesystem::path const& source, format_arg format,
                                     profile_arg profile, bq::doc const* settings,
                                     Tree root) const {
    auto const chosen = prepare(format, profile, settings, &source);
    return with_name(source, [&] {
        if (is_large_regular_file(source)) {
            std::error_code error;
            bq::mapped_file const mapping(source, error);
            if (!error) {
                return read_view(chosen, mapping.bytes(), std::move(root));
            }
        }
        std::filebuf file;
        file.pubsetbuf(nullptr, 0);
        open_file(file, source, std::ios_base::in, chosen);
        format::detail::stream_buffer_lease lease;
        read_file_to_end(file, lease.buffer(), chosen);
        return read_view(chosen, lease.buffer().bytes(), std::move(root));
    });
}

template <class Tree>
Tree basic_frontend<Tree>::read_bytes(std::span<std::byte const> source, format_arg format,
                                      profile_arg profile, bq::doc const* settings,
                                      Tree root) const {
    return read_view(prepare(format, profile, settings), source, std::move(root));
}

// ADR 0050: an unformatted input function, as the static frontends.
template <class Tree>
Tree basic_frontend<Tree>::read_istream(std::istream& source, format_arg format,
                                        profile_arg profile, bq::doc const* settings,
                                        Tree root) const {
    auto const chosen = prepare(format, profile, settings);
    std::istream::sentry const sentry(source, true);
    if (!sentry) {
        source.setstate(std::ios_base::failbit);
        fail_read(0, chosen);
    }
    format::detail::stream_buffer_lease lease;
    try {
        lease.buffer().read_to_end(*source.rdbuf());
    } catch (...) {
        format::detail::set_badbit(source);
        fail_read(lease.buffer().size(), chosen);
    }
    source.setstate(std::ios_base::eofbit);
    return read_view(chosen, lease.buffer().bytes(), std::move(root));
}

template <class Tree>
Tree basic_frontend<Tree>::read_streambuf(std::streambuf& source, format_arg format,
                                          profile_arg profile, bq::doc const* settings,
                                          Tree root) const {
    auto const chosen = prepare(format, profile, settings);
    format::detail::stream_buffer_lease lease;
    lease.buffer().read_to_end(source);
    return read_view(chosen, lease.buffer().bytes(), std::move(root));
}

template <class Tree>
void basic_frontend<Tree>::write_path(Tree const& tree, std::filesystem::path const& sink,
                                      format_arg format, profile_arg profile,
                                      bq::doc const* settings) const {
    auto const chosen = prepare(format, profile, settings, &sink);
    with_name(sink, [&] {
        std::filebuf file;
        open_file(file, sink, std::ios_base::out | std::ios_base::trunc, chosen);
        auto written = write_by_kind(chosen, tree, file);
        clear_system_error();
        bool const closed = file.close() != nullptr;
        int const close_error = last_system_error();
        if (!written) {
            fail(std::move(written).error(), chosen);
        }
        if (!closed) {
            fail_write(0, chosen, close_error);
        }
    });
}

template <class Tree>
void basic_frontend<Tree>::write_streambuf(Tree const& tree, std::streambuf& sink,
                                           format_arg format, profile_arg profile,
                                           bq::doc const* settings) const {
    auto const chosen = prepare(format, profile, settings);
    if (auto written = write_by_kind(chosen, tree, sink); !written) {
        fail(std::move(written).error(), chosen);
    }
}

// ADR 0049: an unformatted output function; only the sentry may flush (`unitbuf`).
template <class Tree>
void basic_frontend<Tree>::write_ostream(Tree const& tree, std::ostream& sink, format_arg format,
                                         profile_arg profile, bq::doc const* settings) const {
    auto const chosen = prepare(format, profile, settings);
    std::ostream::sentry const sentry(sink);
    if (!sentry) {
        sink.setstate(std::ios_base::badbit);
        fail_write(0, chosen);
    }
    if (auto written = write_by_kind(chosen, tree, *sink.rdbuf()); !written) {
        if (written.error().code == format::errc::sink_full) {
            sink.setstate(std::ios_base::badbit);
        }
        fail(std::move(written).error(), chosen);
    }
}

template class basic_frontend<bq::doc>;
template class basic_frontend<bq::pmr::doc>;

} // namespace bq::format::mux

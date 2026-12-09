#include <bq/format.hpp>
#include <bq/make_tree.hpp>

#include "../tool/bqt.hpp"
#include "file_support.hpp"

#include <boost/test/unit_test.hpp>

#include <filesystem>
#include <initializer_list>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace fid = bq::format::id;

using bq::test::content_of;
using bq::test::scratch_directory;

struct outcome {
    int code;
    std::string out;
    std::string err;
};

outcome run(std::initializer_list<std::string> arguments, std::string const& in = {}) {
    std::vector<std::string> const list(arguments);
    std::istringstream input(in);
    std::ostringstream output;
    std::ostringstream errors;
    int const code = bq::tool::run_bqt(list, input, output, errors);
    return {code, output.str(), errors.str()};
}

class current_directory_scope {
public:
    explicit current_directory_scope(fs::path const& directory) : previous_(fs::current_path()) {
        fs::current_path(directory);
    }
    current_directory_scope(current_directory_scope const&) = delete;
    current_directory_scope& operator=(current_directory_scope const&) = delete;
    ~current_directory_scope() { fs::current_path(previous_); }

private:
    fs::path previous_;
};

bq::doc sample() {
    return bq::make_doc({{"net", {{"host", "a"}, {"port", "80"}}}});
}

std::string text_of(bq::doc const& document, bq::format::format_id format) {
    return bq::mux.write(document, format, {}, bq::doc());
}

bq::doc doc_of(std::string_view text, bq::format::format_id format) {
    return bq::mux.read(text, format, {}, bq::doc());
}

bq::doc payload_doc(std::string_view bytes) {
    bq::doc document;
    document.payload().assign_range(std::as_bytes(std::span(bytes)));
    return document;
}

// Nested `a` Entries `depth` deep: over the default bqd reader limit (max_depth 64) at 100.
std::string deep_bqd(std::size_t depth) {
    std::string text;
    for (std::size_t level = 0; level != depth; ++level) {
        text += "{a";
    }
    text += "~x";
    text.append(depth, '}');
    return text;
}

} // namespace

BOOST_AUTO_TEST_SUITE(bqt)

BOOST_AUTO_TEST_CASE(a_file_source_transcodes_to_a_file_sink_by_extension) {
    scratch_directory scratch;
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.file("a.bqd");

    auto const result = run({source.string(), "-o", sink.string()});

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.err == "");
    BOOST_TEST((doc_of(content_of(sink), fid::bqd) == sample()));
}

BOOST_AUTO_TEST_CASE(stdin_without_a_format_is_bqd_and_f_json_sets_the_stdout_sink) {
    auto const result = run({"-f", "json"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

BOOST_AUTO_TEST_CASE(stdout_without_a_format_is_bqd) {
    scratch_directory scratch;
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));

    auto const result = run({"-i", source.string()});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::bqd) == sample()));
}

BOOST_AUTO_TEST_CASE(a_dash_source_reads_stdin_in_the_format_given_before_it) {
    scratch_directory scratch;
    auto const sink = scratch.file("out");

    auto const result = run({"-f", "json", "-", "-o", sink.string()}, text_of(sample(), fid::json));

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(content_of(sink), fid::bqd) == sample()));
}

BOOST_AUTO_TEST_CASE(an_output_dash_is_stdout) {
    auto const result = run({"-", "-f", "json", "-o", "-"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

BOOST_AUTO_TEST_CASE(input_option_reads_a_file_whose_name_starts_with_a_dash) {
    scratch_directory scratch;
    scratch.write("-a.json", text_of(sample(), fid::json));
    current_directory_scope const inside(scratch.path());

    auto const result = run({"-i", "-a.json", "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

BOOST_AUTO_TEST_CASE(format_option_accepts_an_extension) {
    auto const result = run({"-f", "bqdoc", "-", "-f", "json"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

#if BQ_FORMAT_YAML
BOOST_AUTO_TEST_CASE(a_yml_extension_selects_yaml_for_a_file_and_for_format_option) {
    scratch_directory scratch;
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.file("a.yml");

    auto const by_file = run({source.string(), "-o", sink.string()});
    auto const by_option = run({source.string(), "-f", "yml"});

    BOOST_TEST(by_file.code == 0);
    BOOST_TEST((doc_of(content_of(sink), fid::yaml) == sample()));
    BOOST_TEST(by_option.code == 0);
    BOOST_TEST(by_option.out == content_of(sink));
}
#endif

BOOST_AUTO_TEST_CASE(an_unknown_format_fails_and_lists_the_registered_names) {
    auto const result = run({"-f", "nope"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.find("nope") != std::string::npos);
    BOOST_TEST(result.err.find("bqd, ") != std::string::npos);
    BOOST_TEST(result.err.find("json") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(an_unknown_sink_format_fails_before_any_source_is_read) {
    scratch_directory scratch;
    auto const missing = scratch.file("missing.json");

    auto const result = run({missing.string(), "-f", "nope"});

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.err.starts_with("bqt: sink (-): unknown format 'nope'"));
}

BOOST_AUTO_TEST_CASE(help_prints_usage_to_stdout_and_exits_0) {
    for (std::string const option : {"-h", "--help"}) {
        auto const result = run({option});

        BOOST_TEST(result.code == 0);
        BOOST_TEST(result.out.starts_with("Usage: bqt"));
        BOOST_TEST(result.out.find("--format") != std::string::npos);
        BOOST_TEST(result.err == "");
    }
}

BOOST_AUTO_TEST_CASE(help_wins_over_usage_errors_on_the_same_line) {
    for (auto const& result : {run({"--nope", "-h"}), run({"-o", "a", "-o", "b", "--help"}),
                               run({"-h", "--from", "x", "-o", "a"})}) {
        BOOST_TEST(result.code == 0);
        BOOST_TEST(result.out.starts_with("Usage: bqt"));
        BOOST_TEST(result.err == "");
    }
}

BOOST_AUTO_TEST_CASE(an_unknown_option_fails_on_stderr) {
    auto const result = run({"--nope"});

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.find("--nope") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(a_read_failure_names_the_file_and_writes_nothing) {
    scratch_directory scratch;
    auto const source = scratch.write("bad.json", "{\"a\": ");
    auto const sink = scratch.write("out.bqd", "kept");

    auto const result = run({source.string(), "-o", sink.string()});

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.err.starts_with("bqt: step 1 (" + source.string() + "): "));
    BOOST_TEST(content_of(sink) == "kept");
}

BOOST_AUTO_TEST_CASE(a_missing_file_fails_and_writes_nothing_to_stdout) {
    scratch_directory scratch;
    auto const missing = scratch.file("missing.json");

    auto const result = run({missing.string()});

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.find(missing.string()) != std::string::npos);
}

BOOST_AUTO_TEST_CASE(a_stdin_failure_names_the_dash) {
    auto const result = run({"-f", "json", "-"}, "{");

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.starts_with("bqt: step 1 (-): "));
}

BOOST_AUTO_TEST_CASE(a_sink_failure_names_the_sink) {
    scratch_directory scratch;
    auto const sink = scratch.file("no_such_folder") / "out.json";

    auto const result = run({"-o", sink.string()}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code != 0);
    BOOST_TEST(result.err.starts_with("bqt: sink (" + sink.string() + "): "));
}

BOOST_AUTO_TEST_CASE(a_sink_that_is_also_the_source_is_overwritten_in_place) {
    scratch_directory scratch;
    auto const file = scratch.write("a.json", text_of(sample(), fid::json));
    fs::create_hard_link(file, scratch.file("link.json"));

    auto const result = run({file.string(), "-f", "bqd", "-o", file.string()});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(content_of(file), fid::bqd) == sample()));
    BOOST_TEST(content_of(scratch.file("link.json")) == content_of(file));
}

BOOST_AUTO_TEST_CASE(a_second_dash_source_or_output_is_an_error) {
    BOOST_TEST(run({"-", "-"}).code != 0);
    BOOST_TEST(run({"-o", "a", "-o", "b"}).code != 0);
}

BOOST_AUTO_TEST_CASE(several_sources_merge_in_order_later_payloads_win_and_entries_are_kept) {
    scratch_directory scratch;
    auto const first = scratch.write(
        "a.json", text_of(bq::make_doc({{"net", {{"host", "a"}, {"port", "80"}}}}), fid::json));
    auto const second = scratch.write(
        "b.bqd", text_of(bq::make_doc({{"net", {{"port", "81"}, {"tls", "on"}}}}), fid::bqd));

    auto const result = run({first.string(), second.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) ==
                bq::make_doc({{"net", {{"host", "a"}, {"port", "81"}, {"tls", "on"}}}})));
}

BOOST_AUTO_TEST_CASE(from_takes_the_tree_at_its_path_in_the_source) {
    auto const result = run({"--from", "net", "-", "-f", "json"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == bq::make_doc({{"host", "a"}, {"port", "80"}})));
}

BOOST_AUTO_TEST_CASE(resolve_example_takes_a_subtree_of_a_file) {
    scratch_directory scratch;
    auto const source = scratch.write(
        "a.json",
        text_of(bq::make_doc({{"net", {{"servers", {{"a", "1"}, {"b", "2"}}}, {"port", "80"}}}}),
                fid::json));

    auto const result = run({"--from", "net/servers", source.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == bq::make_doc({{"a", "1"}, {"b", "2"}})));
}

#if BQ_FORMAT_YAML && BQ_FORMAT_TOML
BOOST_AUTO_TEST_CASE(merge_example_merges_json_yaml_and_toml_into_a_bqd_file) {
    scratch_directory scratch;
    auto const first = scratch.write("a.json", text_of(bq::make_doc({{"a", "1"}}), fid::json));
    auto const second = scratch.write("b.yaml", text_of(bq::make_doc({{"b", "2"}}), fid::yaml));
    auto const third = scratch.write("c.toml", text_of(bq::make_doc({{"c", "3"}}), fid::toml));
    current_directory_scope in_scratch(scratch.path());

    auto const result = run({"a.json", "b.yaml", "c.toml", "-o", "all.bqd"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.out == "");
    BOOST_TEST((doc_of(content_of(scratch.file("all.bqd")), fid::bqd) ==
                bq::make_doc({{"a", "1"}, {"b", "2"}, {"c", "3"}})));
}
#endif

BOOST_AUTO_TEST_CASE(from_fails_on_a_miss_or_an_ambiguous_match_and_names_the_step) {
    scratch_directory scratch;
    auto const first = scratch.write("a.json", text_of(sample(), fid::json));
    auto const twice =
        scratch.write("b.bqd", text_of(bq::make_doc({{"k", "1"}, {"k", "2"}}), fid::bqd));

    auto const missing = run({first.string(), "--from", "nope", "-i", first.string()});
    auto const ambiguous = run({"--from", "k", twice.string()});

    BOOST_TEST(missing.code == 1);
    BOOST_TEST(missing.out == "");
    BOOST_TEST(missing.err.starts_with("bqt: step 2 (" + first.string() + "): "));
    BOOST_TEST(missing.err.find("missing") != std::string::npos);
    BOOST_TEST(ambiguous.code == 1);
    BOOST_TEST(ambiguous.err.starts_with("bqt: step 1 (" + twice.string() + "): "));
    BOOST_TEST(ambiguous.err.find("ambiguous") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(into_merges_at_its_path_and_creates_it_when_missing) {
    scratch_directory scratch;
    auto const base = scratch.write("base.json", text_of(sample(), fid::json));
    auto const over =
        scratch.write("over.bqd", text_of(bq::make_doc({{"host", "b"}, {"tls", "on"}}), fid::bqd));

    auto const existing = run({base.string(), "--into", "net", over.string(), "-f", "json"});
    auto const created = run({base.string(), "--into", "cfg/x", over.string(), "-f", "json"});

    BOOST_TEST(existing.code == 0);
    BOOST_TEST((doc_of(existing.out, fid::json) ==
                bq::make_doc({{"net", {{"host", "b"}, {"port", "80"}, {"tls", "on"}}}})));
    BOOST_TEST(created.code == 0);
    BOOST_TEST((doc_of(created.out, fid::json) ==
                bq::make_doc({{"net", {{"host", "a"}, {"port", "80"}}},
                              {"cfg", {{"x", {{"host", "b"}, {"tls", "on"}}}}}})));
}

BOOST_AUTO_TEST_CASE(options_reset_after_each_source) {
    scratch_directory scratch;
    auto const first = scratch.write("a.json", text_of(sample(), fid::json));
    auto const second = scratch.write("b.json", text_of(bq::make_doc({{"tls", "on"}}), fid::json));

    auto const result =
        run({"--into", "x", "--from", "net", first.string(), second.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) ==
                bq::make_doc({{"x", {{"host", "a"}, {"port", "80"}}}, {"tls", "on"}})));
}

BOOST_AUTO_TEST_CASE(from_or_into_in_front_of_the_sink_is_a_usage_error) {
    scratch_directory scratch;
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.write("out.json", "kept");

    for (std::string const option : {"--from", "--into"}) {
        auto const to_stdout = run({source.string(), option, "net"});
        auto const to_file = run({source.string(), option, "net", "-o", sink.string()});

        BOOST_TEST(to_stdout.code == 2);
        BOOST_TEST(to_stdout.out == "");
        BOOST_TEST(to_stdout.err.find(option) != std::string::npos);
        BOOST_TEST(to_file.code == 2);
        BOOST_TEST(to_file.err.find(option) != std::string::npos);
    }
    BOOST_TEST(content_of(sink) == "kept");
}

BOOST_AUTO_TEST_CASE(merge_and_locator_syntax_errors_name_the_step_and_write_nothing) {
    scratch_directory scratch;
    auto const twice =
        scratch.write("twice.bqd", text_of(bq::make_doc({{"k", "1"}, {"k", "2"}}), fid::bqd));
    auto const first = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.write("out.json", "kept");

    auto const merge = run({first.string(), twice.string(), "-o", sink.string()});
    auto const syntax = run({"--into", "a~9", twice.string(), "-o", sink.string()});

    BOOST_TEST(merge.code == 1);
    BOOST_TEST(merge.err.starts_with("bqt: step 2 (" + twice.string() + "): "));
    BOOST_TEST(merge.err.find("merge") != std::string::npos);
    BOOST_TEST(syntax.code == 1);
    BOOST_TEST(syntax.err.starts_with("bqt: step 1 (" + twice.string() + "): "));
    BOOST_TEST(content_of(sink) == "kept");
}

BOOST_AUTO_TEST_CASE(replace_erases_the_tree_at_into_then_merges) {
    scratch_directory scratch;
    auto const base = scratch.write("base.json", text_of(sample(), fid::json));
    auto const over =
        scratch.write("over.bqd", text_of(bq::make_doc({{"host", "b"}, {"tls", "on"}}), fid::bqd));

    auto const result = run({base.string(), "--into", "net", "-r", over.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.err == "");
    BOOST_TEST(
        (doc_of(result.out, fid::json) == bq::make_doc({{"net", {{"host", "b"}, {"tls", "on"}}}})));
}

BOOST_AUTO_TEST_CASE(replace_at_the_root_clears_the_output_merged_so_far) {
    scratch_directory scratch;
    auto const base = scratch.write("base.json", text_of(sample(), fid::json));
    auto const over = scratch.write("over.bqd", text_of(bq::make_doc({{"tls", "on"}}), fid::bqd));

    auto const result = run({base.string(), "--replace", over.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == bq::make_doc({{"tls", "on"}})));
}

BOOST_AUTO_TEST_CASE(replace_on_a_missing_into_path_creates_it_as_a_merge_does) {
    scratch_directory scratch;
    auto const base = scratch.write("base.json", text_of(sample(), fid::json));
    auto const over = scratch.write("over.bqd", text_of(bq::make_doc({{"tls", "on"}}), fid::bqd));

    auto const result = run({base.string(), "--into", "cfg/x", "-r", over.string(), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST(
        (doc_of(result.out, fid::json) == bq::make_doc({{"net", {{"host", "a"}, {"port", "80"}}},
                                                        {"cfg", {{"x", {{"tls", "on"}}}}}})));
}

BOOST_AUTO_TEST_CASE(replace_in_front_of_the_sink_is_a_usage_error) {
    scratch_directory scratch;
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.write("out.json", "kept");

    auto const to_stdout = run({source.string(), "-r"});
    auto const to_file = run({source.string(), "-r", "-o", sink.string()});

    BOOST_TEST(to_stdout.code == 2);
    BOOST_TEST(to_stdout.out == "");
    BOOST_TEST(to_stdout.err.find("--replace") != std::string::npos);
    BOOST_TEST(to_file.code == 2);
    BOOST_TEST(content_of(sink) == "kept");
}

BOOST_AUTO_TEST_CASE(erase_removes_its_tree_in_order_between_sources) {
    scratch_directory scratch;
    auto const first = scratch.write(
        "a.json", text_of(bq::make_doc({{"net", {{"old", "1"}, {"port", "80"}}}}), fid::json));
    auto const second =
        scratch.write("b.json", text_of(bq::make_doc({{"net", {{"old", "2"}}}}), fid::json));

    auto const before = run({first.string(), "--erase", "net/old", "-f", "json"});
    auto const between =
        run({first.string(), "-e", "net/old", second.string(), "-e", "net/port", "-f", "json"});

    BOOST_TEST(before.code == 0);
    BOOST_TEST(before.err == "");
    BOOST_TEST((doc_of(before.out, fid::json) == bq::make_doc({{"net", {{"port", "80"}}}})));
    BOOST_TEST(between.code == 0);
    BOOST_TEST((doc_of(between.out, fid::json) == bq::make_doc({{"net", {{"old", "2"}}}})));
}

BOOST_AUTO_TEST_CASE(erase_on_a_miss_is_a_no_op) {
    auto const result =
        run({"-", "--erase", "net/nope", "-e", "nope/x", "-e", "net#5", "-f", "json"},
            text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.err == "");
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

BOOST_AUTO_TEST_CASE(erase_on_an_ambiguous_match_fails_names_the_step_and_writes_nothing) {
    scratch_directory scratch;
    auto const sink = scratch.write("out.bqd", "kept");
    auto const twice = text_of(bq::make_doc({{"x", {{"k", "1"}, {"k", "2"}}}}), fid::bqd);

    auto const result = run({"-", "--erase", "x/k", "-o", sink.string()}, twice);

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.err.starts_with("bqt: step 2 (--erase x/k): "));
    BOOST_TEST(result.err.find("ambiguous") != std::string::npos);
    BOOST_TEST(content_of(sink) == "kept");
}

BOOST_AUTO_TEST_CASE(options_pending_when_erase_appears_are_a_usage_error) {
    for (std::string const option : {"-f", "--from", "--into"}) {
        auto const result =
            run({"-", option, "json", "--erase", "net"}, text_of(sample(), fid::bqd));

        BOOST_TEST(result.code == 2);
        BOOST_TEST(result.out == "");
        BOOST_TEST(result.err.find("--erase") != std::string::npos);
    }
    for (std::string const flag : {"-r", "--payload"}) {
        auto const result = run({"-", flag, "--erase", "net"}, text_of(sample(), fid::bqd));

        BOOST_TEST(result.code == 2);
    }
}

BOOST_AUTO_TEST_CASE(replace_and_erase_examples_change_a_file_in_place) {
    scratch_directory scratch;
    auto const base = scratch.write(
        "base.json",
        text_of(bq::make_doc({{"cfg", {{"a", "1"}}}, {"net", {{"old", "x"}}}}), fid::json));
    auto const over = scratch.write("over.json", text_of(bq::make_doc({{"b", "2"}}), fid::json));

    auto const replaced =
        run({base.string(), "--into", "cfg", "-r", over.string(), "-o", base.string()});
    auto const erased = run({base.string(), "--erase", "net/old", "-o", base.string()});

    BOOST_TEST(replaced.code == 0);
    BOOST_TEST(erased.code == 0);
    BOOST_TEST((doc_of(content_of(base), fid::json) ==
                bq::make_doc({{"cfg", {{"b", "2"}}}, {"net", {}}})));
}

BOOST_AUTO_TEST_CASE(text_source_is_read_as_bqd_by_default) {
    auto const result = run({"-t", text_of(sample(), fid::bqd), "-f", "json"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::json) == sample()));
}

BOOST_AUTO_TEST_CASE(text_source_uses_the_format_given_before_it) {
    auto const result = run({"-f", "json", "-t", R"({"a":"1"})"});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(result.out, fid::bqd) == bq::make_doc({{"a", "1"}})));
}

BOOST_AUTO_TEST_CASE(a_text_source_failure_names_it_as_text) {
    auto const result = run({"-", "-t", "{a~1"}, text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.err.starts_with("bqt: step 2 (--text): "));
    BOOST_TEST(result.out == "");
}

BOOST_AUTO_TEST_CASE(payload_text_example_sets_a_value) {
    scratch_directory scratch;
    auto const in = scratch.write("in.json", text_of(sample(), fid::json));
    auto const out = scratch.file("out.json");

    auto const result = run({in.string(), "--into", "net/port", "--payload", "-t", "8080", "-f",
                             "json", "-o", out.string()});

    BOOST_TEST(result.code == 0);
    BOOST_TEST((doc_of(content_of(out), fid::json) ==
                bq::make_doc({{"net", {{"host", "a"}, {"port", "8080"}}}})));
}

BOOST_AUTO_TEST_CASE(payload_file_example_attaches_a_file) {
    scratch_directory scratch;
    std::string const icon("\x89PNG\r\n\x00\xff", 8);
    auto const image = scratch.write("icon.png", icon);
    auto const source = scratch.write("a.json", text_of(sample(), fid::json));
    auto const sink = scratch.file("a.bqd");

    auto const result =
        run({"--into", "icon", "--payload", image.string(), source.string(), "-o", sink.string()});

    bq::doc expected;
    expected[bq::locator("icon")] = payload_doc(icon);
    expected.merge(sample());
    auto const output = doc_of(content_of(sink), fid::bqd);
    BOOST_TEST(result.code == 0);
    BOOST_TEST(output.at(bq::locator("icon")).children().empty());
    BOOST_TEST((output == expected));
}

BOOST_AUTO_TEST_CASE(payload_stdin_source_is_raw_bytes_with_no_children) {
    auto const text = text_of(sample(), fid::bqd);

    auto const result = run({"--payload", "-", "-f", "json"}, text);

    auto const output = doc_of(result.out, fid::json);
    BOOST_TEST(result.code == 0);
    BOOST_TEST(output.children().empty());
    BOOST_TEST((output == payload_doc(text)));
}

BOOST_AUTO_TEST_CASE(from_on_a_payload_source_is_a_usage_error) {
    auto const result = run({"--from", "net", "--payload", "-t", "8080"});

    BOOST_TEST(result.code == 2);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.find("--payload") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(payload_sink_example_extracts_a_payload) {
    scratch_directory scratch;
    std::string const icon("\x89PNG\r\n\x00\xff", 8);
    bq::doc document = sample();
    document[bq::locator("icon")] = payload_doc(icon);
    auto const source = scratch.write("a.bqd", text_of(document, fid::bqd));
    auto const sink = scratch.file("icon.png");

    auto const result = run({"--from", "icon", source.string(), "--payload", "-o", sink.string()});

    BOOST_TEST(result.code == 0);
    BOOST_TEST(content_of(sink) == icon);
}

BOOST_AUTO_TEST_CASE(payload_sink_writes_the_root_payload_and_ignores_children) {
    bq::doc document = sample();
    document.payload().assign_range(std::as_bytes(std::span(std::string_view("root"))));

    auto const result = run({"-", "--payload"}, text_of(document, fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.out == "root");
}

BOOST_AUTO_TEST_CASE(p_selects_a_profile_of_the_source_format) {
    auto const native = run({"-f", "json", "-t", R"({"a":1})"});
    auto const interop = run({"-f", "json", "-p", "interop", "-t", R"({"a":1})"});

    BOOST_TEST(native.code == 0);
    BOOST_TEST((doc_of(native.out, fid::bqd) == bq::make_doc({{"a", "1"}})));
    BOOST_TEST(interop.code == 0);
    BOOST_TEST((doc_of(interop.out, fid::bqd) ==
                bq::make_doc({{"a", {{bq::self, "1"}, {"$bq:t", "num"}}}})));
}

BOOST_AUTO_TEST_CASE(p_on_the_sink_selects_a_profile_of_the_sink_format) {
    auto const tagged = bq::make_doc({{"a", {{bq::self, "1"}, {"$bq:t", "num"}}}});

    auto const result = run({"-f", "json", "-p", "interop"}, text_of(tagged, fid::bqd));

    BOOST_TEST(result.code == 0);
    BOOST_TEST(result.out == R"({"a":1})");
}

BOOST_AUTO_TEST_CASE(a_profile_the_format_does_not_have_fails_and_names_the_step) {
    scratch_directory scratch;
    auto const source = scratch.write("a.bqd", text_of(sample(), fid::bqd));

    auto const result = run({"-p", "interop", source.string()});

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.starts_with("bqt: step 1 (" + source.string() + "): "));
    BOOST_TEST(result.err.find("'interop'") != std::string::npos);
    BOOST_TEST(result.err.find("native") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(a_source_over_a_reader_limit_fails_by_default) {
    auto const result = run({"-f", "json"}, deep_bqd(100));

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.starts_with("bqt: step 1 (-): "));
}

BOOST_AUTO_TEST_CASE(s_lifts_a_reader_limit_of_its_source) {
    auto const result = run({"-s", "{bqd{max_depth~256}}", "-", "-f", "json"}, deep_bqd(100));

    BOOST_TEST(result.code == 0, result.err);
    BOOST_TEST(result.out.starts_with(R"({"a":{"a":)"));
}

BOOST_AUTO_TEST_CASE(settings_file_after_the_source_lifts_its_reader_limit) {
    scratch_directory scratch;
    auto const source = scratch.write("big.bqd", deep_bqd(100));
    auto const limits = scratch.write("limits.json", R"({"bqd":{"max_depth":"256"}})");

    auto const result = run({source.string(), "-S", limits.string(), "-f", "json"});

    BOOST_TEST(result.code == 0, result.err);
    BOOST_TEST(result.out.starts_with(R"({"a":{"a":)"));
}

BOOST_AUTO_TEST_CASE(settings_file_after_the_output_applies_to_the_sink) {
    scratch_directory scratch;
    auto const settings = scratch.write("no_runs.bqd", "{bqd{max_run~0}}");
    auto const sink = scratch.file("out.bqd");

    auto const result = run({"-", "-o", sink.string(), "--settings-file", settings.string()},
                            text_of(sample(), fid::bqd));

    BOOST_TEST(result.code == 0, result.err);
    BOOST_TEST(text_of(sample(), fid::bqd).find('~') != std::string::npos);
    BOOST_TEST(content_of(sink).find('~') == std::string::npos);
    BOOST_TEST((doc_of(content_of(sink), fid::bqd) == sample()));
}

BOOST_AUTO_TEST_CASE(lift_a_reader_limit_example) {
    scratch_directory scratch;
    auto const source = scratch.write("big.bqd", deep_bqd(100));
    auto const limits = scratch.write("limits.json", R"({"bqd":{"max_entries":"100000"}})");

    auto const result =
        run({"-S", limits.string(), "-s", "{bqd{max_depth~256}}", source.string(), "-f", "json"});

    BOOST_TEST(result.code == 0, result.err);
    BOOST_TEST(result.out.starts_with(R"({"a":{"a":)"));
}

BOOST_AUTO_TEST_CASE(repeated_s_merge_in_order_over_the_settings_file) {
    scratch_directory scratch;
    auto const common = scratch.write("common.bqd", "{bqd{max_depth~8}}");
    auto const deep = deep_bqd(10);

    auto const later_wins = run({"-S", common.string(), "-s", "{bqd{max_depth~4}}", "-s",
                                 "{bqd{max_depth~16}}", "-t", deep});
    auto const earlier_loses = run({"-S", common.string(), "-s", "{bqd{max_depth~16}}", "-s",
                                    "{bqd{max_depth~4}}", "-t", deep});

    BOOST_TEST(later_wins.code == 0, later_wins.err);
    BOOST_TEST(earlier_loses.code == 1);
    BOOST_TEST(earlier_loses.err.starts_with("bqt: step 1 (--text): "));
}

BOOST_AUTO_TEST_CASE(s_does_not_affect_other_endpoints) {
    scratch_directory scratch;
    auto const common = scratch.write("common.bqd", "{bqd{max_depth~8}}");
    auto const deep = deep_bqd(10);

    auto const result =
        run({"-S", common.string(), "-s", "{bqd{max_depth~16}}", "-t", deep, "-t", deep});

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.starts_with("bqt: step 2 (--text): "));
}

BOOST_AUTO_TEST_CASE(unreadable_s_text_fails_and_names_the_endpoint) {
    auto const result = run({"-s", "{bqd", "-t", "{a~1}"});

    BOOST_TEST(result.code == 1);
    BOOST_TEST(result.out == "");
    BOOST_TEST(result.err.starts_with("bqt: step 1 (--text): settings '{bqd': "));
}

BOOST_AUTO_TEST_CASE(a_settings_value_a_format_rejects_fails_and_names_the_endpoint) {
    auto const source = run({"-s", "{bqd{max_depth~x}}", "-t", "{a~1}"});
    auto const sink = run({"-t", "{a~1}", "-s", "{bqd{bogus~1}}"});

    BOOST_TEST(source.code == 1);
    BOOST_TEST(source.err.starts_with("bqt: step 1 (--text): "));
    BOOST_TEST(source.err.find("max_depth") != std::string::npos);
    BOOST_TEST(sink.code == 1);
    BOOST_TEST(sink.out == "");
    BOOST_TEST(sink.err.starts_with("bqt: sink (-): "));
    BOOST_TEST(sink.err.find("bogus") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(an_unreadable_settings_file_fails_and_names_it) {
    scratch_directory scratch;
    auto const missing = scratch.file("missing.json");
    auto const broken = scratch.write("broken.json", "{");

    auto const no_file = run({"-S", missing.string(), "-t", "{a~1}"});
    auto const no_document = run({"-S", broken.string(), "-t", "{a~1}"});

    BOOST_TEST(no_file.code == 1);
    BOOST_TEST(no_file.out == "");
    BOOST_TEST(no_file.err.starts_with("bqt: settings file (" + missing.string() + "): "));
    BOOST_TEST(no_document.code == 1);
    BOOST_TEST(no_document.err.starts_with("bqt: settings file (" + broken.string() + "): "));
}

BOOST_AUTO_TEST_CASE(p_or_s_pending_when_erase_appears_are_a_usage_error) {
    auto const profile = run({"-t", "{a~1}", "-p", "native", "--erase", "a"});
    auto const settings = run({"-t", "{a~1}", "-s", "{bqd{max_depth~8}}", "--erase", "a"});

    BOOST_TEST(profile.code == 2);
    BOOST_TEST(settings.code == 2);
}

BOOST_AUTO_TEST_CASE(a_second_settings_file_is_a_usage_error) {
    auto const result = run({"-S", "a.json", "-t", "{a~1}", "-S", "b.json"});

    BOOST_TEST(result.code == 2);
    BOOST_TEST(result.err.find("'-S'") != std::string::npos);
}

BOOST_AUTO_TEST_SUITE_END()

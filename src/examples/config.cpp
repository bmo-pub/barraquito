#include <bq/doc.hpp>
#include <bq/format.hpp>

#include <filesystem>
#include <iostream>
#include <ranges>
#include <string>

int main(int argc, char** argv) {
    using namespace bq::literals;

    std::filesystem::path const base = argc > 1 ? argv[1] : "app.json";
    std::filesystem::path const override = argc > 2 ? argv[2] : "override.yaml";

    bq::doc config = bq::mux.read(base);

    std::string const host = config.as<std::string>("server/host"_loc);
    int const port = config.as<int>("server/port"_loc);
    std::cout << "server: " << host << ':' << port << '\n';

    int const workers = config.as<int>("server/workers"_loc, 4);
    std::cout << "workers: " << workers << '\n';

    for (bq::doc const& plugin : config.children("plugins"_loc) | std::views::values) {
        std::cout << "plugin: " << plugin.as<std::string>() << '\n';
    }

    config.put("server/workers"_loc, workers);
    config.put("plugins"_loc / bq::append(), "audio");

    config.merge(bq::mux.read(override));
    std::cout << "port after merge: " << config.as<int>("server/port"_loc) << '\n';

    bq::mux.write(config, std::filesystem::path("app.out.json"));
    bq::mux.write(config, std::filesystem::path("app.out.yaml"));
    std::cout << "wrote app.out.json and app.out.yaml\n";
}

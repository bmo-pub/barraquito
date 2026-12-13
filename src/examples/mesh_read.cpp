#include "mesh.hpp"

#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqz.hpp>
#include <bq/format/json.hpp>
#include <bq/mapped_file.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <span>
#include <string_view>

namespace {

mesh::aabb measure(std::span<mesh::vec3 const> const positions) {
    mesh::aabb box{positions.front(), positions.front()};
    for (mesh::vec3 const& position : positions) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            box.min[axis] = std::min(box.min[axis], position[axis]);
            box.max[axis] = std::max(box.max[axis], position[axis]);
        }
    }
    return box;
}

void report(std::string_view const name, bq::doc_view const& view) {
    auto const positions = view.as<std::span<mesh::vec3 const>>(mesh::positions);
    auto const indices = view.as<std::span<std::uint32_t const>>(mesh::indices);
    auto const& stored = view.as<mesh::aabb const&>(mesh::bounds);
    auto const measured = measure(positions);

    std::cout << name << ": " << view.as<std::string_view>(mesh::title) << ", "
              << positions.size() << " vertices, " << indices.size() / 3 << " triangles, "
              << "height " << stored.min[2] << ".." << stored.max[2]
              << (measured.min == stored.min && measured.max == stored.max ? " (verified)"
                                                                           : " (MISMATCH)")
              << '\n';
}

} // namespace

int main() {
    using namespace bq::literals;

    auto const plain = bq::bqd.view(bq::mapped_file("terrain.bqd"));
    if (!plain) {
        std::cerr << "terrain.bqd: read error at byte " << plain.error().offset << '\n';
        return 1;
    }
    report("terrain.bqd", *plain);

    auto const packed = bq::bqz.view(bq::mapped_file("terrain.bqz"));
    if (!packed) {
        std::cerr << "terrain.bqz: read error at byte " << packed.error().offset << '\n';
        return 1;
    }
    report("terrain.bqz", *packed);

    std::cout << "Properties as JSON: ";
    bq::json.write(plain->at("Properties"_loc), std::cout, bq::profile::native);
    std::cout << '\n';

    bq::doc editable(*plain);
    editable.put(mesh::material, "snow");
    std::cout << "material in the copy: " << editable.as<std::string>(mesh::material)
              << ", in the file: " << plain->as<std::string_view>(mesh::material) << '\n';
}

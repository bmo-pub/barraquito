#include "mesh.hpp"

#include <bq/format.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

bq::doc make_grid(std::uint32_t const size) {
    bq::flexarray<mesh::vec3> positions(std::size_t(size) * size);
    bq::flexarray<mesh::vec3> normals(positions.size(), mesh::vec3{0.0f, 0.0f, 1.0f});
    mesh::aabb box{{0.0f, 0.0f, 0.0f}, {float(size - 1), float(size - 1), 0.0f}};

    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            float const height = std::sin(float(x) * 0.1f) * std::cos(float(y) * 0.1f);
            positions[y * size + x] = {float(x), float(y), height};
            box.min[2] = std::fmin(box.min[2], height);
            box.max[2] = std::fmax(box.max[2], height);
        }
    }

    bq::flexarray<std::uint32_t> indices(std::size_t(size - 1) * (size - 1) * 6);
    std::size_t next = 0;
    for (std::uint32_t y = 0; y + 1 < size; ++y) {
        for (std::uint32_t x = 0; x + 1 < size; ++x) {
            std::uint32_t const corner = y * size + x;
            for (std::uint32_t const index :
                 {corner, corner + 1, corner + size, corner + 1, corner + size + 1, corner + size}) {
                indices[next++] = index;
            }
        }
    }

    bq::doc grid;
    grid.put(mesh::positions, std::move(positions));
    grid.put(mesh::normals, std::move(normals));
    grid.put(mesh::indices, std::move(indices));
    grid.put(mesh::title, "terrain " + std::to_string(size) + "x" + std::to_string(size));
    grid.put(mesh::material, "grass");
    grid.put(mesh::bounds, bq::bin(box));
    return grid;
}

} // namespace

int main(int argc, char** argv) {
    std::uint32_t const size = argc > 1 ? std::uint32_t(std::stoul(argv[1])) : 256;
    bq::doc const grid = make_grid(size);

    std::cout << grid.as<std::string>(mesh::title) << ": "
              << grid.as<std::span<mesh::vec3 const>>(mesh::positions).size() << " vertices, "
              << grid.as<std::span<std::uint32_t const>>(mesh::indices).size() / 3
              << " triangles\n";

    bq::mux.write(grid, std::filesystem::path("terrain.bqd"));
    bq::mux.write(grid, std::filesystem::path("terrain.bqz"));
    std::cout << "terrain.bqd: " << std::filesystem::file_size("terrain.bqd") << " bytes\n"
              << "terrain.bqz: " << std::filesystem::file_size("terrain.bqz") << " bytes\n";
}

#pragma once

#include <bq/doc.hpp>

#include <array>
#include <cstdint>

namespace mesh {

using namespace bq::literals;

using vec3 = std::array<float, 3>;

struct aabb {
    vec3 min;
    vec3 max;
};

inline constexpr auto positions = "Streams/Vertices/Positions"_loc;
inline constexpr auto normals = "Streams/Vertices/Normals"_loc;
inline constexpr auto indices = "Topology/Faces/Indices"_loc;
inline constexpr auto title = "Properties/Title"_loc;
inline constexpr auto material = "Properties/Material"_loc;
inline constexpr auto bounds = "Properties/Metrical/Aabb"_loc;

} // namespace mesh

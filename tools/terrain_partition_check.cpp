#include <cstdlib>
#include <iostream>
#include "io/binary.h"
#include "resources/detail/terrain_partition.h"
#include "resources/terrain.h"
int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::decode_terrain;
  using flanker::format_error;
  using flanker::partition_flat_terrain;
  using flanker::point2s;
  using flanker::read_file;
  using flanker::vector3s;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_terrain_partition_check FIXTURE"};
    }
    auto const bytes{read_file(argv[1])};
    binary_reader fixture{binary_view{bytes}};
    auto const magic{fixture.take(4)};
    if(std::string{magic.begin(), magic.end()} != "TPC1") {
      throw format_error{"invalid partition fixture"};
    }
    size_t cases{0};
    size_t total{0};
    while(fixture.remaining()) {
      auto const length{fixture.read<uint32_t>()};
      auto const raw{fixture.take(length)};
      binary_reader node{binary_view{raw}};
      if(node.read<uint16_t>() != 0x2005) {
        throw format_error{"expected flat terrain"};
      }
      auto const material{node.read<int16_t>()};
      auto const radius{node.read<uint16_t>()};
      auto const cutoff{node.read<int16_t>()};
      auto const count{node.read<uint16_t>()};
      std::vector<point2s> vertices;
      for(size_t i{0}; i < count; ++i) {
        vertices.push_back({node.read<int16_t>(), node.read<int16_t>()});
      }
      node.done();
      flanker::bytes tile;
      auto const word{[&](uint16_t value){
        tile.push_back(static_cast<uint8_t>(value));
        tile.push_back(static_cast<uint8_t>(value >> 8));
      }};
      word(0);
      word(static_cast<uint16_t>(length + 8));
      word(0x2003);
      word(1);
      word(static_cast<uint16_t>(length));
      word(static_cast<uint16_t>(length));
      tile.insert(tile.end(), raw.begin(), raw.end());
      auto const decoded{decode_terrain(tile, "000000.map", true)};
      auto const expected{fixture.read<uint32_t>()};
      auto const actual{partition_flat_terrain(vertices)};
      if(actual.size() != expected || decoded.geometry->children.size() != expected) {
        throw format_error{"partition count differs at case " + std::to_string(cases)};
      }
      for(size_t j{0}; j < expected; ++j) {
        auto const &piece{decoded.geometry->children[j]};
        if(piece.material != material || piece.radius != radius || piece.cutoff != cutoff) {
          throw format_error{"alternate loader changed polygon attributes"};
        }
        auto const n{fixture.read<uint32_t>()};
        if(actual[j].size() != n || piece.vertices.size() != n) {
          throw format_error{"part size differs at case " + std::to_string(cases)};
        }
        for(size_t k{0}; k < n; ++k) {
          point2s const wanted{fixture.read<int16_t>(), fixture.read<int16_t>()};
          if(vertices.at(actual[j][k]) != wanted || piece.vertices[k] != vector3s{wanted[0], wanted[1], 0}) {
            throw format_error{"vertex differs at case " + std::to_string(cases)};
          }
        }
      }
      ++cases;
      total += expected;
    }
    std::cout << cases << " native alternate-loader polygons matched (" << total << " output pieces)\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}

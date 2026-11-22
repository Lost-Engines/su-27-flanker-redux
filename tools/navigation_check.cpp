#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "flight/detail/navigation.h"
#include "resources/game_data.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::read_file;
using flanker::state_record;
using flanker::vector3i;
void append(bytes &data, uint32_t value) {
  for(size_t i{0}; i < 4; ++i) { data.push_back(static_cast<uint8_t>(value >> (i * 8))); }
}
} // anonymous namespace

int main(int argc, char const *const *argv) try {
  if(argc != 3) {
    throw std::invalid_argument{"usage: flanker_navigation_check ASSETS FIXTURES"};
  }
  game_data const data{argv[1]};
  auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
  binary_reader r{binary_view{file}};
  auto const magic{r.take(4)};
  if(std::string{magic.begin(), magic.end()} != "NAV1") {
    throw format_error{"not a NAV1 file"};
  }
  size_t cases{0};
  while(r.remaining()) {
    auto const kind{r.read<uint32_t>()}, size{r.read<uint32_t>()}, expected_size{r.read<uint32_t>()};
    binary_reader input{binary_view{r.take(size)}}; auto const expected{r.take(expected_size)};
    auto const raw{input.take(0x4c)}; bytes record{raw.begin(), raw.end()}; state_record c{record};
    flanker::flight::detail::environment e{data.image}; e.blocks.clear();
    uint32_t const count{input.read<uint32_t>()}; if(count > 64) { throw format_error{"too many navigation blocks"}; }
    for(uint32_t i{0}; i < count; ++i) {
      auto const address{input.read<uint32_t>()};
      auto const length{input.read<uint32_t>()};
      auto const b{input.take(length)};
      e.blocks.emplace(address, bytes{b.begin(), b.end()});
    }
    uint32_t const airport{input.read<uint32_t>()}; vector3i target; for(auto &v : target) { v = input.read<int32_t>(); } input.done();
    uint32_t result{0};
    using flanker::flight::detail::altitude_guidance;
    using flanker::flight::detail::build_approach;
    using flanker::flight::detail::heading_guidance;
    using flanker::flight::detail::initialise_navigation;
    using flanker::flight::detail::localiser_guidance;
    using flanker::flight::detail::next_navigation_mode;
    using flanker::flight::detail::update_navigation;
    using flanker::flight::detail::waypoint_geometry;
    switch(kind) {
    case 0: result = build_approach(e, airport); break;
    case 1: initialise_navigation(c, e); break;
    case 2: next_navigation_mode(c, e); break;
    case 3: altitude_guidance(c, e); break;
    case 4: heading_guidance(c, e); break;
    case 5: localiser_guidance(c, e); break;
    case 6: waypoint_geometry(c, e, target); break;
    case 7: update_navigation(c, e); break;
    default: throw format_error{"unknown navigation fixture operation"};
    }
    input.done();
    uint32_t result{0};
    using flanker::flight::detail::altitude_guidance;
    using flanker::flight::detail::build_approach;
    using flanker::flight::detail::heading_guidance;
    using flanker::flight::detail::initialise_navigation;
    using flanker::flight::detail::localiser_guidance;
    using flanker::flight::detail::next_navigation_mode;
    using flanker::flight::detail::update_navigation;
    using flanker::flight::detail::waypoint_geometry;
    switch(kind) {
    case 0:
      result = build_approach(e, airport);
      break;
    case 1:
      initialise_navigation(c, e);
      break;
    case 2:
      next_navigation_mode(c, e);
      break;
    case 3:
      altitude_guidance(c, e);
      break;
    case 4:
      heading_guidance(c, e);
      break;
    case 5:
      localiser_guidance(c, e);
      break;
    case 6:
      waypoint_geometry(c, e, target);
      break;
    case 7:
      update_navigation(c, e);
      break;
    default:
      throw format_error{"unknown navigation fixture operation"};
    }
    bytes out{record};
    for(auto const &[address, block] : e.blocks) {
      out.insert(out.end(), block.begin(), block.end());
    }
    append(out, result);
    if(!std::ranges::equal(out, expected)) {
      size_t i{0};
      while(i < out.size() && i < expected.size() && out[i] == expected[i]) {
        ++i;
      }
      std::cerr << "Navigation case " << cases << " operation " << kind << " difference at byte " << i << std::endl;
      for(size_t j{i}; j < std::min(i + 12, std::min(out.size(), expected.size())); ++j) {
        std::cerr << j << ": " << int{out[j]} << '/' << int{expected[j]} << std::endl;
      }
      return EXIT_FAILURE;
    }
    ++cases;
  }
  std::cout << cases << " complete navigation cases matched" << std::endl;
  return EXIT_SUCCESS;
} catch(std::exception const &e) {
  std::cerr << e.what() << std::endl;
  return EXIT_FAILURE;
}

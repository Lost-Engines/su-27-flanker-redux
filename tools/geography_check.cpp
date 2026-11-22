#include <cstdlib>
#include <iostream>
#include "flight/airports.h"
#include "flight/terrain_queries.h"
#include "resources/game_data.h"

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_geography_check ASSETS"};
    }
    flanker::game_data const data{argv[1]};
    flanker::flight::terrain_queries const terrain{data.terrain};
    flanker::flight::airports const airports{data.image};
    int operation;
    while(std::cin >> operation) {
      flanker::vector3i start;
      for(auto &value : start) {
        std::cin >> value;
      }
      if(operation == 1) {
        flanker::vector3i end;
        for(auto &value : end) {
          std::cin >> value;
        }
        auto const result{terrain.segment(start, end)};
        std::cout << result.fraction << ' ' << result.position.has_value();
        if(result.position) {
          for(auto const value : *result.position) {
            std::cout << ' ' << value;
          }
        }
      } else if(operation == 2) {
        std::cout << terrain.height(start) << ' ' << terrain.height_bound(start, false) << ' ' << terrain.height_bound(start, true);
      } else if(operation == 3) {
        auto const &nearest{airports.nearest(start)};
        auto const *landing{airports.landing_surface(start)};
        std::cout << nearest.identifier << ' ' << (landing ? landing->identifier : 0) << ' ' << -nearest.heading;
        for(auto const value : nearest.runway_start(data.trigonometry)) {
          std::cout << ' ' << value;
        }
      } else {
        throw std::invalid_argument{"unknown geography operation"};
      }
      if(!std::cin) {
        throw std::invalid_argument{"truncated geography input"};
      }
      std::cout << '\n';
    }
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}

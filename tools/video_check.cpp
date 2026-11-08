#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include "render/flight_view.h"
#include "render/geometry.h"
#include "render/video.h"

namespace {
void check(bool v,char const *message) { if(!v) { throw std::runtime_error{message}; } }
template<class F> void rejects(F f) { try { f(); } catch(std::invalid_argument const &) { return; } throw std::runtime_error{"invalid video option accepted"}; }
}
int main(int argc,char **argv) {
  using namespace flanker;
  check(argc == 2 || argc == 3,"usage: video_check ASSETS [CAPTURES]");
  check(!parse_resolution("auto") && !parse_resolution("window"),"automatic resolution");
  check(parse_resolution("3840x2160") == point2s{3840,2160},"fixed 4K resolution");
  for(auto text : {"", "1920", "1920x", "1920x1080junk", "0x480", "9000x480", "640x-480"}) { rejects([&] { parse_resolution(text); }); }
  for(auto text : {"", "nan", "inf", "29", "151", "90deg"}) { rejects([&] { parse_fov(text); }); }
  check(parse_fov("90.5") == 90.5,"fractional FOV");
  view_context view; perspective(view,{640,480});
  check(view.frustum == vector3s{10000,7500,17320} && view.scales == vector3s{12288,16384,7094},"default 4:3 projection changed");
  for(point2s size : {point2s{640,480},point2s{1193,677},point2s{3840,2160},point2s{768,1024},point2s{8192,320}}) {
    for(double fov : {30.,60.,90.,120.,150.}) {
      perspective(view,size,fov);
      double const fx{double(size[0])*view.scales[0]/view.scales[2]/2},fy{double(size[1])*view.scales[1]/view.scales[2]/2};
      double const expected{size[0]/(2*std::tan(fov*std::numbers::pi/360.))};
      check(std::abs(fx/expected-1) < .006 && std::abs(fx/fy-1) < .006,"FOV/aspect projection mismatch");
      check(*std::min_element(view.scales.begin(),view.scales.end()) > 0 && *std::max_element(view.scales.begin(),view.scales.end()) <= 16384,"projection scale overflow");
    }
    perspective(view,size);
    check(std::abs(double(view.frustum[1])/view.frustum[2]-7500./17320.) < .0002,"resizing changed default vertical FOV");
  }
  framebuffer layer{4,4},output{8,8}; layer.coverage.resize(16); layer.clear(0); output.clear(7);
  layer.point({-1,-1},0); layer.line({0,-1},{1,-1},2); output.composite(layer,2);
  check(output.pixels[0]==7 && output.pixels[2*8+2]==0 && output.pixels[2*8+4]==2,"transparent layer lost opaque black or horizontal lines");
  game_data data{argv[1]};
  auto scenario{decode_mission(read_file(std::filesystem::path{argv[1]}/"mission/t_freef.mis"))};
  simulation::mission_runtime run{data,scenario};
  for(int i{0};i<8;++i) { run.step(); }
  // Translating the original cockpit into a larger logical canvas must not
  // change any of its pixels, including mirrors beyond the old 640x480 clip.
  for(auto head : {point2s{0,0},point2s{-256,192},point2s{256,192},point2s{0,256}}) {
    cockpit_renderer native{data},panoramic{data};
    framebuffer reference{640,480},wide{1280,960}; reference.clear(42); wide.clear(42);
    auto native_state{run.presentation_state()},wide_state{native_state};
    native_state.put<uint8_t>(0x4645d0,3); wide_state.put<uint8_t>(0x4645d0,3);
    auto const p{run.telemetry()};
    native.draw(reference,p,0,head[0],head[1],&native_state);
    panoramic.draw(wide,p,0,head[0],head[1],&wide_state);
    for(int y{0}; y<480; ++y) { for(int x{0}; x<640; ++x) {
      check(reference.pixels[static_cast<size_t>(y*640+x)]==wide.pixels[static_cast<size_t>((y+240)*1280+x+320)],"panoramic cockpit differs from the original after translation");
    } }
    if(argc==3) { std::filesystem::create_directories(argv[2]); wide.save_ppm(std::filesystem::path{argv[2]}/("mirrors-"+std::to_string(head[0])+"-"+std::to_string(head[1])+".ppm"),data.palette); }
  }
  flight_view flight{data};
  for(auto const camera : {flight_camera::cockpit,flight_camera::outside}) {
    flight.select(camera);
    for(auto const &[size,fov] : std::array<std::pair<point2s,double>,5>{{{{1193,677},30},{{1920,1080},90},{{3840,2160},75},{{768,1024},120},{{1920,1080},150}}}) {
      output.resize(size[0],size[1]); flight.horizontal_fov = fov; flight.draw(output,run);
      check(std::count(output.pixels.begin(),output.pixels.end(),output.pixels[0]) < static_cast<ptrdiff_t>(output.pixels.size()*9/10),"scene is unexpectedly blank");
      if(argc==3) { std::filesystem::create_directories(argv[2]); output.save_ppm(std::filesystem::path{argv[2]}/(std::to_string(int(camera))+"-"+std::to_string(size[0])+"-"+std::to_string(int(fov))+".ppm"),flight.palette()); }
    }
  }
  // Pitch/bank extremes exercise the expanded sky range, including looking
  // straight down and wide frusta whose corner heights no longer fit int16.
  auto p{run.telemetry()}; flight.select(flight_camera::cockpit); flight.horizontal_fov=150.; output.resize(1280,720);
  for(int angle : {-4096,-3000,3000,4096}) { auto q=p; rotate(q.basis,2,angle,data.trigonometry); flight.draw(output,q,0); }
  std::cout << "Video options, square-pixel projection, transparent cockpit layers and ten high-resolution flight views passed\n";
}

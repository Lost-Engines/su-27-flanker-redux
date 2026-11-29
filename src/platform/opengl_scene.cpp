#include "opengl_scene.h"
#include <algorithm>
#include <bit>
#include <GLFW/glfw3.h>
#include "render/opengl_commands.h"

namespace flanker {
namespace {
GLenum constexpr renderbuffer_target{0x8d41}, stencil_attachment{0x8d20}, depth_attachment{0x8d00}, depth_stencil{0x88f0}, renderbuffer_binding{0x8ca7};
GLenum constexpr framebuffer_target{0x8d40}, colour_attachment{0x8ce0}, framebuffer_binding{0x8ca6}, framebuffer_complete{0x8cd5};
template<typename T> T load(char const *name, char const *extension) {
  auto fn{glfwGetProcAddress(name)};
  if(!fn) {
    fn = glfwGetProcAddress(extension);
  }
  if(!fn) {
    throw format_error{"OpenGL framebuffer objects are unavailable"};
  }
  return reinterpret_cast<T>(fn);
}
void colour(std::array<rgb, 256> const &palette, uint8_t index, uint8_t alpha = 255) {
  auto const &c{palette[index]};
  glColor4ub(c.red, c.green, c.blue, alpha);
}
void projection(framebuffer const &target, bool native) {
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  int const width{target.width}, height{target.height};
  if(native && target.full_viewport) {
    // A crop still receives vertices relative to the full mirror's optical centre.
    double const left{-target.origin[0] - .5}, top{-target.origin[1] - .5};
    glOrtho(left, left + width, top + height, top, -1, 1);
  } else if(native) {
    glOrtho(-width / 2, width / 2 - 1, height / 2 - 1, -height / 2, -1, 1);
  } else {
    glOrtho(0, width, height, 0, -1, 1);
  }
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
}
void opaque() {
  glDisable(GL_BLEND);
  glDisable(GL_POLYGON_STIPPLE);
  glShadeModel(GL_FLAT);
}
} // anonymous namespace
struct opengl_scene::implementation {
  using generate = void (APIENTRY *)(GLsizei, GLuint *);
  using remove = void (APIENTRY *)(GLsizei, GLuint const *);
  using bind = void (APIENTRY *)(GLenum, GLuint);
  using attach = void (APIENTRY *)(GLenum, GLenum, GLenum, GLuint, GLint);
  using status = GLenum (APIENTRY *)(GLenum);
  using storage = void (APIENTRY *)(GLenum, GLenum, GLsizei, GLsizei);
  using attach_buffer = void (APIENTRY *)(GLenum, GLenum, GLenum, GLuint);
  generate gen{load<generate>("glGenFramebuffers", "glGenFramebuffersEXT")};
  remove del{load<remove>("glDeleteFramebuffers", "glDeleteFramebuffersEXT")};
  bind use{load<bind>("glBindFramebuffer", "glBindFramebufferEXT")};
  attach texture{load<attach>("glFramebufferTexture2D", "glFramebufferTexture2DEXT")};
  status check{load<status>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT")};
  generate gen_mask{load<generate>("glGenRenderbuffers", "glGenRenderbuffersEXT")};
  remove del_mask{load<remove>("glDeleteRenderbuffers", "glDeleteRenderbuffersEXT")};
  bind use_mask{load<bind>("glBindRenderbuffer", "glBindRenderbufferEXT")};
  storage mask_storage{load<storage>("glRenderbufferStorage", "glRenderbufferStorageEXT")};
  attach_buffer attach_mask{load<attach_buffer>("glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT")};
  std::vector<uint32_t> transfer_pixels;
  GLuint buffer{0};
  GLuint image{0};
  GLuint mask{0};
  int width{0};
  int height{0};
  implementation() {
    gen(1, &buffer);
    glGenTextures(1, &image);
    gen_mask(1, &mask);
  }
  ~implementation() {
    del(1, &buffer);
    glDeleteTextures(1, &image);
    del_mask(1, &mask);
  }
  struct restore {
    implementation &self;
    GLint previous{0};
    GLint matrix{0};
    explicit restore(implementation &self) : self{self} {
      glGetIntegerv(framebuffer_binding, &previous);
      glGetIntegerv(GL_MATRIX_MODE, &matrix);
      glPushAttrib(GL_ALL_ATTRIB_BITS);
      glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
      glMatrixMode(GL_PROJECTION);
      glPushMatrix();
      glMatrixMode(GL_MODELVIEW);
      glPushMatrix();
    }
    ~restore() {
      self.use(framebuffer_target, static_cast<GLuint>(previous));
      glMatrixMode(GL_MODELVIEW);
      glPopMatrix();
      glMatrixMode(GL_PROJECTION);
      glPopMatrix();
      glMatrixMode(static_cast<GLenum>(matrix));
      glPopClientAttrib();
      glPopAttrib();
    }
  };
  void begin(framebuffer const &target) {
    use(framebuffer_target, buffer);
    glBindTexture(GL_TEXTURE_2D, image);
    if(width != target.width || height != target.height) {
      width = target.width;
      height = target.height;
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      texture(framebuffer_target, colour_attachment, GL_TEXTURE_2D, image, 0);
      GLint previous_mask{};
      glGetIntegerv(renderbuffer_binding, &previous_mask);
      use_mask(renderbuffer_target, mask);
      mask_storage(renderbuffer_target, depth_stencil, width, height);
      attach_mask(framebuffer_target, stencil_attachment, renderbuffer_target, mask);
      attach_mask(framebuffer_target, depth_attachment, renderbuffer_target, mask);
      use_mask(renderbuffer_target, static_cast<GLuint>(previous_mask));
    }
    if(check(framebuffer_target) != framebuffer_complete) {
      throw format_error{"OpenGL scene target is incomplete"};
    }
    glDrawBuffer(colour_attachment);
    glReadBuffer(colour_attachment);
    glViewport(0, 0, width, height);
    for(auto flag : {GL_DEPTH_TEST, GL_CULL_FACE, GL_LIGHTING, GL_FOG, GL_TEXTURE_2D, GL_ALPHA_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_DITHER}) {
      glDisable(static_cast<GLenum>(flag));
    }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelZoom(1, -1);
    opaque();
    projection(target, false);
    // A newly cleared scene needs just its background colour. Other batches
    // can start with an indexed or true-colour image already on the surface.
    if(target.colour_coverage.empty() && std::equal(target.pixels.begin() + 1, target.pixels.end(), target.pixels.begin())) {
      auto const &c{target.scene_palette[target.pixels.front()]};
      glClearColor(c.red / 255.f, c.green / 255.f, c.blue / 255.f, 1.f);
      glClear(GL_COLOR_BUFFER_BIT);
    } else {
      target.rgba(target.scene_palette, transfer_pixels);
      glRasterPos2i(0, 0);
      glDrawPixels(width, height, GL_RGBA, GL_UNSIGNED_BYTE, transfer_pixels.data());
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(1);
    glPointSize(1);
  }
};
opengl_scene::opengl_scene() : state{std::make_unique<implementation>()} {}
opengl_scene::~opengl_scene() = default;
void opengl_scene::draw(framebuffer &target, std::span<draw_command const> commands) {
  auto &s{*state};
  implementation::restore restore{s};
  s.begin(target);
  auto const &palette{target.scene_palette};
  auto const size{target.scene_size()};
  point2s const view_centre{narrow16(size[0] / 2), narrow16(size[1] / 2)};
  auto const submission_origin{target.full_viewport ? view_centre : target.origin};
  auto const [offset_x, offset_y]{target.scene_offset()};
  // Keep the indexed sample semantics, but draw the software commands in one
  // batch. In particular, the shadow receiver mask must span the whole scene.
  scene_samples samples;
  target.draw(commands, &samples);
  size_t ground_index{0};
  size_t mesh_index{0};
  bool native_projection{false};
  bool blending{false};
  bool stippling{false};
  bool smooth_shading{false};
  uint32_t current_colour{65536};
  int current_point_size{1};
  shadow_layer current_shadow{shadow_layer::none};
  std::array<uint8_t, 128> current_mask{};
  bool have_mask{false};
  auto const pipeline{[&](bool native, bool blend = false, bool stipple = false, bool smooth = false){
    if(native != native_projection) {
      projection(target, native);
      native_projection = native;
    }
    if(blend != blending) {
      if(blend) {
        glEnable(GL_BLEND);
      } else {
        glDisable(GL_BLEND);
      }
      blending = blend;
    }
    if(stipple != stippling) {
      if(stipple) {
        glEnable(GL_POLYGON_STIPPLE);
      } else {
        glDisable(GL_POLYGON_STIPPLE);
      }
      stippling = stipple;
    }
    if(smooth != smooth_shading) {
      glShadeModel(smooth ? GL_SMOOTH : GL_FLAT);
      smooth_shading = smooth;
    }
  }};
  auto const ink{[&](uint8_t index, uint8_t alpha = 255){
    uint32_t const key{uint32_t{index} | uint32_t{alpha} << 8};
    if(key != current_colour) {
      colour(palette, index, alpha);
      current_colour = key;
    }
  }};
  auto const point_size{[&](int size){
    if(size != current_point_size) {
      glPointSize(static_cast<GLfloat>(size));
      current_point_size = size;
    }
  }};
  bool const shadows{std::ranges::any_of(commands, [](auto const &c){return c.shadow == shadow_layer::shadow;})};
  if(shadows) {
    glStencilMask(255);
    glClearStencil(1);
    glClear(GL_STENCIL_BUFFER_BIT);
  }
  auto const pixel{[&](int x, int y, uint8_t index){
    ink(index);
    glVertex2f(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
  }};
  auto const bitmap{[&](std::span<uint8_t const> raw, point2s point, uint8_t index){
    binary_view const bits{raw};
    auto const w{bits.read<uint16_t>(0)};
    auto const hf{bits.read<uint16_t>(2)};
    auto const stride{bits.read<uint16_t>(8)};
    int const h{hf & 32767};
    int const x0{point[0] + target.origin[0] - bits.read<int16_t>(4)};
    int const y0{point[1] + target.origin[1] - bits.read<int16_t>(6)};
    bits.range(10, static_cast<size_t>(h) * stride);
    glBegin(GL_POINTS);
    for(int y{0}; y < h; ++y) {
      for(int x{0}; x < w; ++x) {
        int const bit{hf & 32768 ? x & 7 : 7 - (x & 7)};
        if(raw[static_cast<size_t>(10 + y * stride + x / 8)] & (1 << bit)) {
          pixel(x0 + x, y0 + y, index);
        }
      }
    }
    glEnd();
  }};
  for(auto const &c : commands) {
    auto const shadow{shadows ? c.shadow : shadow_layer::none};
    if(shadow != current_shadow) {
      if(shadow == shadow_layer::none) {
        glDisable(GL_STENCIL_TEST);
      } else {
        glEnable(GL_STENCIL_TEST);
        if(shadow == shadow_layer::shadow) {
          glStencilMask(0);
          glStencilFunc(GL_EQUAL, 1, 255);
          glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        } else {
          glStencilMask(255);
          glStencilFunc(GL_ALWAYS, shadow == shadow_layer::receiver ? 1 : 0, 255);
          glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        }
      }
      current_shadow = shadow;
    }
    if(c.mesh || (c.kind == drawing_kind::line && c.mark_scale > 1)) {
      if(c.kind == drawing_kind::fill) {
        auto const &spans{samples.mesh_spans.at(mesh_index++)};
        if(spans.empty()) {
          continue;
        }
        pipeline(false);
        ink(c.colour);
        glBegin(GL_QUADS);
        for(auto const &[x0, end, y] : spans) {
          glVertex2i(x0, y);
          glVertex2i(end, y);
          glVertex2i(end, y + 1);
          glVertex2i(x0, y + 1);
        }
        glEnd();
      } else {
        pipeline(false);
        glBegin(GL_LINES);
        target.stroke_segments(c.points, c.closed, c.mesh ? target.mesh_pixel_size() : c.mark_scale, [&](point2s a, point2s b){
          pixel(a[0] + target.origin[0], a[1] + target.origin[1], c.colour);
          pixel(b[0] + target.origin[0], b[1] + target.origin[1], c.colour);
        });
        glEnd();
      }
    } else if(!c.terrain_triangles.empty()) {
      pipeline(true, false, false, true);
      int const dx{submission_origin[0] - view_centre[0]};
      int const dy{submission_origin[1] - view_centre[1]};
      glBegin(GL_TRIANGLES);
      for(auto const &v : c.terrain_triangles) {
        ink(v.colour);
        // With the native orthographic matrix, z = 1 puts the near plane at w = 1.
        glVertex4i(v.x + dx * v.w, v.y + dy * v.w, 1, v.w);
      }
      glEnd();
    } else if(c.kind == drawing_kind::fill) {
      if(auto p=prepare_opengl_polygon(c, size[0], size[1], submission_origin)) {
        pipeline(true, p->blend, p->stipple, p->smooth);
        if(p->stipple && target.full_viewport) {
          // GL stipple rows count up from the bottom. Each row repeats one byte.
          auto const mask{p->mask};
          int const rows{(size[1] - offset_y - target.height) & 31};
          for(size_t i{0}; i < mask.size(); ++i) {
            p->mask[i] = std::rotl(mask[(i + static_cast<size_t>(4 * rows)) % mask.size()], offset_x & 7);
          }
        }
        if(p->stipple && (!have_mask || current_mask != p->mask)) {
          glPolygonStipple(p->mask.data());
          current_mask = p->mask;
          have_mask = true;
        }
        glBegin(p->radial ? GL_TRIANGLE_FAN : GL_POLYGON);
        for(size_t i{0}; i < p->points.size(); ++i) {
          ink(p->colours[i], p->alphas.empty() ? p->alpha : p->alphas[i]);
          glVertex2i(p->points[i][0], p->points[i][1]);
        }
        glEnd();
      }
    } else {
      switch(c.kind) {
      case drawing_kind::line:
      case drawing_kind::point:
      case drawing_kind::sprite:
        if(auto marks=prepare_opengl_marks(c, size[0], size[1], submission_origin)) {
          pipeline(true);
          ink(c.colour);
          point_size(marks->point_size);
          glBegin(marks->line ? GL_LINE_STRIP : GL_POINTS);
          for(auto p : marks->points) {
            glVertex2i(p[0], p[1]);
          }
          glEnd();
          point_size(1);
        }
        break;
      case drawing_kind::image:
        if(c.image) {
          pipeline(false);
          point_size(1);
          auto const &im{*c.image};
          glBegin(GL_POINTS);
          for(auto p : c.points) {
            for(int y{0}; y < im.height; ++y) {
              for(int x{0}; x < im.width; ++x) {
                auto const at{static_cast<size_t>(y * im.width + x)};
                if(im.coverage[at]) {
                  pixel(p[0] + target.origin[0] - im.origin_x + x, p[1] + target.origin[1] - im.origin_y + y, im.pixels[at]);
                }
              }
            }
          }
          glEnd();
        }
        break;
      case drawing_kind::ground_detail:
        if(!c.ground_marks.empty()) {
          pipeline(false);
          point_size(1);
          uint8_t const index{samples.ground_colours.at(ground_index++)};
          for(auto p : c.ground_marks) {
            if(p[0] < 1) {
              glBegin(GL_POINTS);
              pixel(p[1] + target.origin[0], p[2] + target.origin[1], index);
              glEnd();
            } else {
              bitmap(c.ground_bitmaps[static_cast<size_t>(p[0] & 7)], {p[1], p[2]}, index);
            }
          }
        }
        break;
      default:
        break;
      }
    }
  }
  auto &raw{s.transfer_pixels};
  raw.resize(target.pixels.size());
  glReadPixels(0, 0, target.width, target.height, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
  if(glGetError() != GL_NO_ERROR) {
    throw format_error{"OpenGL scene rendering failed"};
  }
  target.colour_pixels.resize(raw.size());
  target.colour_coverage.assign(raw.size(), 255);
  for(int y{0}; y < target.height; ++y) {
    std::copy_n(raw.begin() + static_cast<ptrdiff_t>((target.height - 1 - y) * target.width), target.width, target.colour_pixels.begin() + static_cast<ptrdiff_t>(y * target.width));
  }
}
} // namespace flanker

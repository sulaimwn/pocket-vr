// SPDX-License-Identifier: GPL-3.0-or-later
// Quest's VR system before OpenXR (vrapi.h), on the same head, hands and screen
// as the OpenXR runtime. Games reach it by the name libvrapi.so (old_names.cpp).
#include "phone/vrapi.h"

#include "phone/game_gles.h"
#include "phone/imports.h"
#include "phone/hands.h"
#include "phone/math.h"
#include "phone/runtime.h"

#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#include <algorithm>
#include <bit>
#include <optional>
#include <span>
#include <thread>

namespace flat::vrapi {
struct Chain {
  std::shared_ptr<phone::Images> images;
  std::vector<std::uint64_t> names;  // of the game's API
  struct Given {
    std::shared_ptr<phone::Images> images;
    unsigned texture = 0;
  };
  std::map<int, Given> given;  // the game's own textures, in place of ours
  jobject surface = nullptr;         // Android's, which a video or a page is drawn on
  std::unique_ptr<phone::BlindSurface> blind;
  bool cube = false;  // its images have six sides
  Sampler sampler{1, 1, 1, 1, {}, 1};
};
}  // namespace flat::vrapi

namespace flat::phone {
namespace {
using namespace flat::vrapi;
using Lock = std::unique_lock<std::recursive_mutex>;
using Name = std::uint64_t;

struct System {
  bool ready = false, vulkan = false;
  bool early = false;  // the game knows only Gear VR's one simple controller and square eyes
  bool passes_on = true;  // what that controller does comes as the headset's own touchpad and Back key, too
  bool wide = false;   // it asks how far it sees to the sides, too
  SystemVulkan device{};
  Name context = 0;  // the one the compositor shares, or its queue
  std::shared_ptr<Compositor> compositor;
  std::mutex drawing;
  std::map<Chain*, std::unique_ptr<Chain>> chains;
  Chain* black = nullptr;
  std::map<int, int> properties;

  Mobile* mobile = nullptr;
  std::uintptr_t entered = 0;
  std::deque<int> events;
  bool shown = false;
  int recentered = 0;
  int space = 0;                  // what positions are given in: 0 from the eyes, else from the floor
  XrPosef transform = kIdentity;  // and the game's own offset in that

  // Frames. `begun`: the frame waited for last.
  Beat beat;
  bool waits = false, begun = true;
  std::condition_variable_any changed;
  struct Shown { Name index; std::int64_t time; };
  Shown last{};
  std::deque<Shown> told;

  RigState input;
  bool asked[2]{true, true};
  std::int64_t read = 0;  // when the game last read them
  std::int64_t shaking[2]{};
  float shaken[2]{};  // how strongly
};
System& vr() {
  [[clang::no_destroy]] static System value;
  return value;
}
bool valid(const Mobile* mobile) { return mobile && mobile == vr().mobile; }
double seconds(std::int64_t time) { return double(time) * 1e-9; }
std::int64_t when(double seconds) { return seconds > 0 ? std::int64_t(seconds * 1e9) : now_ns(); }

// Each thing a game asks for and does not get, once.
void once(const char* what, long long detail = 0) {
  static std::mutex mutex;
  static std::set<std::pair<std::string, long long>> said;
  std::lock_guard lock(mutex);
  if (said.size() < 100 && said.emplace(what, detail).second) PHONE_WARN("VrApi: %s (%lld)", what, detail);
}

// What the phone's OpenGL ES can do. Games ask before they have a context, so this has its own for a moment.
bool gl_can(std::string_view extension) {
  static const std::string all = [] {
    std::string out;
    std::thread([&] {
      const auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
      const EGLint wanted[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
      const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, tiny[]{EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
      EGLConfig config;
      EGLint count = 0;
      if (!eglInitialize(display, nullptr, nullptr) || !eglChooseConfig(display, wanted, &config, 1, &count) || !count) return;
      const auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
      const auto surface = eglCreatePbufferSurface(display, config, tiny);
      if (eglMakeCurrent(display, surface, surface, context))
        if (const auto* text = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS))) out = " " + std::string(text) + " ";
      eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      eglDestroySurface(display, surface);
      eglDestroyContext(display, context);
    }).join();
    return out;
  }();
  return all.contains(" " + std::string(extension) + " ");
}

// --- Places ------------------------------------------------------------------------
XrPosef base(int space) {
  Space at;
  at.offset = kIdentity;
  at.reference = space == 0 ? XR_REFERENCE_SPACE_TYPE_LOCAL : XR_REFERENCE_SPACE_TYPE_STAGE;
  return locate(at, now_ns()).pose;
}
XrPosef origin() { return compose(base(vr().space), vr().transform); }
Motion motion(const XrPosef& pose, XrVector3f linear, XrVector3f angular, std::int64_t time) {
  const auto to_game = inverse(origin());
  Motion out{};
  out.pose = compose(to_game, pose);
  out.linear = rotate(to_game.orientation, linear);
  out.angular = rotate(to_game.orientation, angular);
  out.time = seconds(time);
  out.ahead = seconds(time - now_ns());
  return out;
}
Matrix view_matrix(const XrPosef& eye) {
  const auto to_eye = inverse(eye);
  const Vec x = rotate(to_eye.orientation, {1, 0, 0}), y = rotate(to_eye.orientation, {0, 1, 0}), z = rotate(to_eye.orientation, {0, 0, 1});
  const Vec p = to_eye.position;
  return {{{x.x, y.x, z.x, p.x}, {x.y, y.y, z.y, p.y}, {x.z, y.z, z.z, p.z}, {0, 0, 0, 1}}};
}
Matrix projection_matrix() {
  const Projection f(rig().fov());
  const float near = 0.1f;
  return {{{2 / (f.right - f.left), 0, (f.right + f.left) / (f.right - f.left), 0},
           {0, 2 / (f.up - f.down), (f.up + f.down) / (f.up - f.down), 0},
           {0, 0, -1, -2 * near},
           {0, 0, -1, 0}}};
}
Eyes eyes(double at) {
  Lock lock(g_lock);
  const auto time = when(at);
  const auto state = rig_at(time);
  Eyes out{};
  out.status = kTracked | kWorn;
  out.head = motion(state.head, state.linear, state.angular, time);
  // As in locate_views: the screen shows the left eye, so that one is the head.
  for (int i = 0; i < 2; ++i) out.eye[i] = {projection_matrix(), view_matrix(compose(out.head.pose, {{0, 0, 0, 1}, {i * kEyeDistance, 0, 0}}))};
  return out;
}
// For a game that has left VR and goes on asking: nobody is tracked, and nothing is turned. Zeros alone have no length to divide by,
// and a game that reckons on with what is no number may never come back out of a loop (RTCW, when the player took a call).
Eyes nobody() {
  Eyes out{};
  out.head.pose = kIdentity;
  for (auto& eye : out.eye) eye = {projection_matrix(), view_matrix(kIdentity)};
  return out;
}

// --- Images --------------------------------------------------------------------------
// The compositor works beside the game's own context or device, whenever that is first known.
bool connect(EGLDisplay display, EGLContext context, Name queue = 0) {
  auto& s = vr();
  const Name wanted = s.vulkan ? queue : Name(context);
  if (s.compositor && (!wanted || wanted == s.context)) return true;
  if (s.vulkan) {
    if (!s.device.device) return false;
    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    binding.instance = VkInstance(s.device.instance);
    binding.physicalDevice = VkPhysicalDevice(s.device.physical);
    binding.device = VkDevice(s.device.device);
    // The first queue is the one games use. Its images stay with the compositor, so a later one is not taken.
    if (s.compositor) return true;
    s.compositor = make_vulkan_compositor(binding, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  } else {
    if (!context) return false;
    XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    binding.display = display ? display : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    binding.context = context;
    s.compositor.reset();  // two cannot have the screen's window
    s.compositor = make_gles_compositor(binding);
  }
  s.context = wanted;
  return s.compositor != nullptr;
}

Chain* make_chain(std::int64_t format, int width, int height, int levels, int faces, int layers, int count) {
  Lock lock(g_lock);
  auto& s = vr();
  // Plugins ask for empty ones before the game has a size for them.
  width = std::max(width, 1), height = std::max(height, 1);
  if (levels <= 0) levels = levels < 0 ? std::bit_width(unsigned(std::max(width, height))) : 1;
  if (count < 1 || count > 16 || layers < 1 || layers > 2 || (faces != 1 && faces != 6) || !connect(eglGetCurrentDisplay(), eglGetCurrentContext())) {
    once("images refused, of format", format);
    return nullptr;
  }
  XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
  info.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
  info.format = format;
  info.sampleCount = 1;
  info.width = std::uint32_t(width), info.height = std::uint32_t(height);
  info.faceCount = std::uint32_t(faces), info.arraySize = std::uint32_t(layers), info.mipCount = std::uint32_t(levels);
  auto chain = std::make_unique<Chain>();
  if (XR_FAILED(s.compositor->create_images(info, chain->images, std::uint32_t(count))) || !chain->images->prepare()) {
    once("images could not be made, of format", format);
    return nullptr;
  }
  const auto name = [&]<class Image>(Image kind, auto of) {
    std::vector<Image> images(std::size_t(count), kind);
    chain->images->enumerate(std::uint32_t(count), reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()));
    for (const auto& image : images) chain->names.push_back(Name(of(image)));
  };
  if (s.vulkan) name(XrSwapchainImageVulkanKHR{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR}, [](const auto& i) { return i.image; });
  else name(XrSwapchainImageOpenGLESKHR{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR}, [](const auto& i) { return i.image; });
  chain->cube = faces == 6;
  PHONE_LOG("VrApi: %d images of %dx%dx%d%s, format 0x%llx", count, width, height, layers, faces == 6 ? ", six sides" : "", static_cast<long long>(format));
  const auto out = chain.get();
  s.chains.emplace(out, std::move(chain));
  return out;
}
Chain* find(Chain* chain) { return vr().chains.contains(chain) ? chain : nullptr; }
Name image_name(Chain* chain, int index) {
  Lock lock(g_lock);
  return find(chain) && index >= 0 && std::size_t(index) < chain->names.size() ? chain->names[std::size_t(index)] : 0;
}

// --- Layers --------------------------------------------------------------------------
// The inverse of a 3x3 matrix by its rows; none when it squeezes everything onto a line.
struct Inverse {
  Vec x, y, z;
  Vec operator()(float a, float b, float c) const { return x * a + y * b + z * c; }
};
std::optional<Inverse> undo(Vec a, Vec b, Vec c) {
  const float volume = dot(a, cross(b, c)), size = length(a) * length(b) * length(c);
  if (!std::isfinite(volume) || std::abs(volume) <= 1e-7f * size) return std::nullopt;
  return Inverse{cross(b, c) * (1 / volume), cross(c, a) * (1 / volume), cross(a, b) * (1 / volume)};
}
Vec row(const Matrix& m, int i) { return {m.m[i][0], m.m[i][1], m.m[i][2]}; }

// Turns a point of the image into one of the layer, before its scale and offset.
struct Place {
  float scale_x, scale_y, x, y;
  Place(float across, float up, float right, float down) : scale_x(across), scale_y(up), x(right), y(down) {}
  explicit Place(const Matrix& m) : Place(m.m[0][0], m.m[1][1], m.m[0][2], m.m[1][2]) {}
  bool valid() const { return std::isfinite(scale_x) && std::isfinite(scale_y) && scale_x != 0 && scale_y != 0; }
};

class Layers {
 public:
  explicit Layers(std::span<const Layer* const> all) : project_(rig().fov()) {
    // The picture is what the game drew: the others are seen from where it drew it.
    for (const auto* layer : all)
      if (layer && layer->type == kPicture && !(layer->flags & kWithHead) &&
          reinterpret_cast<std::uintptr_t>(reinterpret_cast<const Picture*>(layer)->eye[0].chain) > 2) {  // not the system's own
        eye_ = normal(reinterpret_cast<const Picture*>(layer)->head.pose);
        placed_ = true;
        break;
      }
    if (!placed_) eye_ = compose(inverse(origin()), rig_at(now_ns()).head);
    for (const auto* layer : all)
      if (layer) add(*layer);
  }
  std::vector<Draw> draws;
  bool black = false;  // the system's own is behind everything

 private:
  static XrPosef normal(const XrPosef& pose) { return {normalized(pose.orientation), pose.position}; }

  bool start(const Layer& layer, Chain* chain, int index) {
    draw_ = {};
    draw_.blend = !(layer.source == kOne && layer.destination == kZero);
    draw_.premultiplied = layer.source == kOne;
    draw_.scale = {layer.color.x, layer.color.y, layer.color.z, layer.color.w};
    if (layer.source == kOneMinusAlpha) {  // the picture shows where it is see-through
      draw_.scale.a = -layer.color.w;
      draw_.bias.a = 1;
    }
    if (chain == reinterpret_cast<Chain*>(1)) {  // the system's own black
      if (!draw_.blend && draws.empty()) return black = true, false;
      auto& s = vr();
      if (!s.black) s.black = make_chain(s.vulkan ? VK_FORMAT_R8G8B8A8_UNORM : GL_RGBA8, 1, 1, 1, 1, 1, 1);
      chain = s.black, index = 0;
      draw_.scale = {0, 0, 0, 0};
      draw_.bias = {0, 0, 0, layer.color.w};
    }
    if (!find(chain) || index < 0 || std::size_t(index) >= chain->names.size()) {
      once("a layer without an image, of type", layer.type);
      return false;
    }
    draw_.images = chain->images;
    draw_.index = std::uint32_t(index);
    if (const auto own = chain->given.find(index); own != chain->given.end()) draw_.images = own->second.images, draw_.index = 0;
    return true;
  }
  void finish() {
    if (!draw_.triangles.empty()) draws.push_back(std::move(draw_));
  }

  void add(const Layer& layer) {
    switch (layer.type) {
      case kPicture: {
        const auto& l = reinterpret_cast<const Picture&>(layer);
        return add_flat(layer, l.head, l.eye[0]);
      }
      case kFlat: {
        const auto& l = reinterpret_cast<const Curved&>(layer);
        return add_flat(layer, l.head, l.eye[0], &l.eye[0].place);
      }
      case kCube: {
        const auto& l = reinterpret_cast<const Cube&>(layer);
        return add_cube(layer, l.head, l.eye[0].chain, l.eye[0].index, l.rays, l.offset);
      }
      case kCylinder: return add_cylinder(reinterpret_cast<const Curved&>(layer));
      case kSphere: return add_sphere(reinterpret_cast<const Sphere&>(layer));
      case kPlacedSphere: {  // its rays end with how large it is, and stand where its middle is
        const auto& l = reinterpret_cast<const Curved&>(layer);
        const auto& eye = l.eye[0];
        const auto& m = eye.rays.m;
        if (const float size = m[3][3]; size > 0 && std::hypot(m[0][3], m[1][3], m[2][3]) > size) return once("a ball seen from outside, of type", layer.type);
        const Sphere around{l.layer, l.head, eye.rays, {{eye.chain, eye.index, eye.rect, eye.place}, {}}};
        return add_sphere(around);
      }
      case kIcon: return add_icon(reinterpret_cast<const Icon&>(layer));
      default: once("a layer that is not shown, of type", layer.type);
    }
  }
  XrPosef seen(const Layer& layer, const Motion& head) const {
    return layer.flags & kWithHead ? kIdentity : compose(inverse(eye_), normal(head.pose));
  }

  // A plane. Its rays give (s, t, q), where s/q and t/q are the image's: turned
  // round, a point of the image gives a ray, whose length keeps the perspective.
  // `whole`: which part of the plane the image is, for one that shows a piece of its picture (a film with a half for each eye).
  template <class Eye>
  void add_flat(const Layer& layer, const Motion& head, const Eye& eye, const Matrix* whole = nullptr) {
    if (find(eye.chain) && eye.chain->cube) return add_cube(layer, head, eye.chain, eye.index, eye.rays, {});  // Gear VR's first years knew no other kind of layer
    if (!start(layer, eye.chain, eye.index)) return;
    const auto turn = seen(layer, head).orientation;
    const auto ray_row = [&](int i) {
      const auto& m = eye.rays.m[i];
      return Vec{m[0], m[1], m[2] - m[3]};
    };
    const vrapi::Rect& r = eye.rect;
    if (const auto ray = undo(ray_row(0), ray_row(1), ray_row(2))) {
      const auto place = whole && Place(*whole).valid() ? Place(*whole) : Place(1, 1, 0, 0);
      const auto at = [&](float s, float t) {
        return (*ray)((r.x + r.width * s - place.x) / place.scale_x, (r.y + r.height * t - place.y) / place.scale_y, 1);
      };
      const float size = 1 / std::max({length(at(0, 0)), length(at(1, 1)), 1e-6f});
      add_grid(1, 1, project_, {r.x, r.y, r.x + r.width, r.y + r.height}, [&](float s, float t) { return rotate(turn, at(s, t) * size); }, draw_.triangles);
    } else {  // every ray gives one point: a colour over everything, as games fade
      const float u = r.x + r.width / 2, v = r.y + r.height / 2;
      add_grid(1, 1, project_, {u, v, u, v}, [&](float s, float t) {
        return Vec{project_.left + (project_.right - project_.left) * s, project_.down + (project_.up - project_.down) * t, -1};
      }, draw_.triangles);
    }
    finish();
  }
  // A sky, or a room seen from one place. Its rays are directions, for which each side is a picture; with an offset the player stands beside
  // the middle, as games do for a scene with a floor.
  void add_cube(const Layer& layer, const Motion& head, Chain* chain, int index, const Matrix& rays, XrVector3f offset) {
    if (!find(chain) || !chain->cube) return once("a cube without six sides, of type", layer.type);
    if (!start(layer, chain, index)) return;
    const auto ray = undo({rays.m[0][0], rays.m[0][1], rays.m[0][2] - rays.m[0][3]}, {rays.m[1][0], rays.m[1][1], rays.m[1][2] - rays.m[1][3]},
                          {rays.m[2][0], rays.m[2][1], rays.m[2][2] - rays.m[2][3]});
    if (!ray) return;
    const auto turn = seen(layer, head).orientation;
    const float away = dot(offset, offset);
    const bool beside = away > 1e-6f && away < 1;
    const auto picture = draw_;
    for (int side = 0; side < 6; ++side) {
      draw_ = picture;
      draw_.layer = std::uint32_t(side);
      add_grid(beside ? 16 : 1, beside ? 16 : 1, project_, {0, 0, 1, 1}, [&](float s, float t) {
        const float x = 2 * s - 1, y = 1 - 2 * t;  // t runs down
        const XrVector3f sides[]{{1, y, -x}, {-1, y, x}, {x, 1, -y}, {x, -1, y}, {x, y, 1}, {-x, y, -1}};
        Vec to = sides[side];
        if (beside) {  // the headset looks up normalize(ray) + offset: which ray meets this point of the side?
          const float along = dot(to, offset), square = dot(to, to);
          to = to * ((along + std::sqrt(along * along - square * (away - 1))) / square) - offset;
        }
        return rotate(turn, (*ray)(to.x, to.y, to.z));
      }, draw_.triangles);
      finish();
    }
  }
  // Half a turn is one image wide, a unit of height one image high, and the
  // middle is ahead. The image's first row is on top, whichever graphics API made
  // it: OpenGL's games turn theirs over, by either matrix.
  void add_cylinder(const Curved& layer) {
    const auto& eye = layer.eye[0];
    const Place place(eye.place);
    if (!place.valid() || !start(layer.layer, eye.chain, eye.index)) return;
    const auto point = undo(row(eye.rays, 0), row(eye.rays, 1), row(eye.rays, 2));
    if (!point) return;
    const auto pose = seen(layer.layer, layer.head);
    const auto& r = eye.rect;
    add_grid(32, 1, project_, {r.x, r.y, r.x + r.width, r.y + r.height}, [&](float s, float t) {
      const float angle = ((r.x + r.width * s - place.x) / place.scale_x - 0.5f) * kPi;
      const float height = 0.5f - (r.y + r.height * t - place.y) / place.scale_y;
      const Vec p = (*point)(std::sin(angle) - eye.rays.m[0][3], height - eye.rays.m[1][3], -std::cos(angle) - eye.rays.m[2][3]);
      return pose.position + rotate(pose.orientation, p);
    }, draw_.triangles);
    finish();
  }
  // The whole turn is one image wide and half a turn, from pole to pole, one image high. The first row is on top.
  void add_sphere(const Sphere& layer) {
    const auto& eye = layer.eye[0];
    const Place place(eye.place);
    if (!place.valid() || !start(layer.layer, eye.chain, eye.index)) return;
    const auto point = undo(row(layer.rays, 0), row(layer.rays, 1), row(layer.rays, 2));
    if (!point) return;
    const auto turn = seen(layer.layer, layer.head).orientation;
    const auto& r = eye.rect;
    const auto range = [](float from, float size, float scale, float offset) {
      const float a = (from - offset) / scale, b = (from + size - offset) / scale;
      return std::pair{std::clamp(std::min(a, b), 0.f, 1.f), std::clamp(std::max(a, b), 0.f, 1.f)};
    };
    const auto [s0, s1] = range(r.x, r.width, place.scale_x, place.x);
    const auto [t0, t1] = range(r.y, r.height, place.scale_y, place.y);
    add_grid(48, 24, project_, {s0 * place.scale_x + place.x, t0 * place.scale_y + place.y, s1 * place.scale_x + place.x, t1 * place.scale_y + place.y},
             [&](float s, float t) {
               const float across = (s0 + (s1 - s0) * s - 0.5f) * 2 * kPi, up = (0.5f - t0 - (t1 - t0) * t) * kPi;
               return rotate(turn, (*point)(std::cos(up) * std::sin(across), std::sin(up), -std::cos(up) * std::cos(across)));
             }, draw_.triangles);
    finish();
  }
  void add_icon(const Icon& icon) {
    if (reinterpret_cast<std::uintptr_t>(icon.chain) <= 2 || icon.scale <= 0 || !start(icon.layer, icon.chain, icon.index)) return;
    const auto turn = about({0, 0, 1}, float(std::remainder(seconds(now_ns()) * icon.speed, 2 * double(kPi))));
    add_grid(1, 1, project_, {0, 0, 1, 1}, [&](float s, float t) {
      // A picture as it comes from its file, with the top row first. Oculus' framework also writes its messages with it.
      return rotate(turn, {(s - 0.5f) * 2 / icon.scale, (0.5f - t) * 2 / icon.scale, 0}) + Vec{0, 0, -1};
    }, draw_.triangles);
    finish();
  }

  Projection project_;
  XrPosef eye_ = kIdentity;
  bool placed_ = false;
  Draw draw_;
};

// --- Frames --------------------------------------------------------------------------
// When a frame will be seen. Asked again about the same one, the same is said.
void tell(Name index, std::int64_t time) {
  auto& s = vr();
  std::erase_if(s.told, [&](const auto& t) { return t.index == index; });
  s.told.push_back({index, time});
  if (s.told.size() > 8) s.told.pop_front();
  s.last = {index, time};
}
std::int64_t display_time(Name index) {
  auto& s = vr();
  for (const auto& t : s.told)
    if (t.index == index) return t.time;
  const auto now = now_ns(), period = Beat::period();
  auto time = s.last.time + (std::int64_t(index) - std::int64_t(s.last.index)) * period;
  if (!s.last.time || time < now + period || time > now + 8 * period) time = now + 2 * period;
  tell(index, time);
  return time;
}

std::int32_t submit(Mobile* mobile, Name index, std::span<const Layer* const> layers) {
  auto& s = vr();
  std::vector<Draw> draws;
  std::shared_ptr<Compositor> compositor;
  bool black = false;
  {
    Lock lock(g_lock);
    if (!valid(mobile)) return kInvalid;
    Layers all(layers);
    draws = std::move(all.draws);
    black = all.black;
    compositor = s.compositor;
    s.begun = true;
    s.changed.notify_all();
  }
  static std::atomic<int> before{-1};
  if (const int now = draws.empty(); before.exchange(now) != now)
    PHONE_LOG("VrApi: %s frame of %zu layers", now ? "nothing to draw in a" : "drawing, first a", layers.size());
  std::vector<std::pair<Images*, std::uint32_t>> done;
  for (const auto& draw : draws) {
    const std::pair used{draw.images.get(), draw.index};
    if (std::ranges::find(done, used) != done.end()) continue;
    draw.images->released(draw.index);  // the game's drawing comes first
    done.push_back(used);
  }
  // Before a game's first picture, what the phone says about its start stays instead of the system's black.
  if (compositor && (!draws.empty() || (black && screen().pictures > 0)) && visible()) {
    std::lock_guard drawing(s.drawing);
    compositor->present(draws);
  }
  Lock lock(g_lock);
  if (s.waits) return kSuccess;
  const auto at = s.beat.next();
  s.last = {index, at + Beat::period()};
  lock.unlock();
  sleep_until(at);
  return kSuccess;
}

// --- The controllers -----------------------------------------------------------------
// Both hands are read from one moment, as a game reads one after the other.
const HandState& controller(int hand) {
  auto& s = vr();
  if (s.asked[hand]) {
    s.input = rig().advance(s.read = now_ns());
    rig().buttons_read();
    s.asked[0] = s.asked[1] = false;
  }
  s.asked[hand] = true;
  return s.input.hands[std::size_t(hand)];
}
// This system gives a controller by the way it points. OpenXR's grip leans back from
// that by 60 degrees, and lies a little behind and below.
XrPosef pointing(const HandState& hand) { return compose(hand.grip, {about_x(-kPi / 3), {0, -0.0196f, -0.046f}}); }
// One simple remote is all the game has: because it is as old as that, or was made for it (GameContext.java).
bool remote() { return vr().early || rig().get(Setting::remote) > 0.5f; }
// The remote is the first in the list, and also goes by that place: some games never look at the number it has there.
std::optional<int> hand_of(std::uint32_t id) {
  if (remote()) return id <= 2 ? std::optional(1) : std::nullopt;
  return id == 1 || id == 2 ? std::optional(int(id) - 1) : std::nullopt;
}

// Gear VR's: a trigger, a touchpad to press and to slide on, and Back.
void read_early(Controller& out) {
  const auto left = controller(0), right = controller(1);
  const auto stick = std::hypot(left.stick.x, left.stick.y) > std::hypot(right.stick.x, right.stick.y) ? left.stick : right.stick;
  if (left.trigger > 0.5f || right.trigger > 0.5f) out.buttons |= kA;
  if (left.primary || right.primary || left.stick_click || right.stick_click) out.buttons |= kMenu;
  if (left.secondary || right.secondary || left.menu) out.buttons |= kBack;
  if (std::hypot(stick.x, stick.y) > 0.15f || (out.buttons & kMenu)) {
    out.pad_touched = 1;
    out.pad = {(stick.x + 1) * 150, (1 - stick.y) * 150};
  }
}
void read_touch(int hand, Controller& out) {
  const auto& h = controller(hand);
  const bool right = hand;
  const auto on = [](bool pressed, std::uint32_t bit) { return pressed ? bit : 0u; };
  out.trigger = h.trigger;
  out.grip = h.squeeze;
  out.raw_stick = {h.stick.x, h.stick.y};
  const bool pushed = std::hypot(h.stick.x, h.stick.y) >= 0.1f;
  if (pushed) out.stick = out.raw_stick;
  out.buttons = on(h.primary, right ? kA : kX) | on(h.secondary, right ? kB : kY) | on(h.menu, kMenu) |
                on(h.stick_click, kStick | (right ? kRightThumb : kLeftThumb)) |  // some plugins read one name of it, some the other
                on(h.trigger > 0.55f, kTrigger) | on(h.squeeze > 0.55f, kGrip);
  // As in components.cpp: a finger rests on a button by pressing it.
  out.touches = on(h.trigger > 0, kTouchTrigger) | on(pushed || h.stick_click, kTouchStick) | on(h.primary, right ? kTouchA : kTouchX) |
                on(h.secondary, right ? kTouchB : kTouchY) |
                on(h.squeeze > 0.5f && !h.primary && !h.secondary && !h.thumb_up, kTouchRest | (right ? kTouchRightRest : kTouchLeftRest));
  // What touches nothing is stretched: the hands of many games point, and put their thumbs up.
  if (!(out.touches & kTouchTrigger)) out.touches |= kPoints;
  if (!(out.touches & ~(kTouchTrigger | kPoints))) out.touches |= kThumbUp;
}

void shake_hand(int hand, float strength, std::int64_t duration) {
  Lock lock(g_lock);
  auto& until = vr().shaking[hand];
  const auto now = now_ns();
  if (strength <= 0) {
    const bool shook = std::exchange(until, 0) > now;
    // Both hands share the phone's motor: the other one goes on.
    const int other = 1 - hand;
    const auto left = vr().shaking[other] - now;
    const auto as_before = vr().shaken[other];
    lock.unlock();
    if (shook && left > 0) shake(std::array{other}, left, as_before);
    else if (shook) vibrate(0, 0);
    return;
  }
  // Some games say so every frame for as long as it lasts, some once.
  auto& before = vr().shaken[hand];
  if (until - now > duration / 2 && std::abs(strength - before) < 0.05f) return;
  before = strength;
  until = now + duration;
  lock.unlock();
  const int hands[]{hand};
  shake(hands, duration, strength);
}

// --- The room: three metres square around the player ---------------------------------
constexpr float kRoom = 1.5f;
Wall wall(XrVector3f point) {
  const auto p = compose(origin(), {{0, 0, 0, 1}, point}).position;  // in the stage
  const bool across = std::abs(p.x) > std::abs(p.z);
  XrVector3f edge = p;
  (across ? edge.x : edge.z) = std::copysign(kRoom, across ? p.x : p.z);
  const auto to_game = inverse(origin());
  const auto closest = compose(to_game, {{0, 0, 0, 1}, edge}).position;
  const float distance = std::abs(across ? edge.x - p.x : edge.z - p.z);
  return {closest, normalized(point - closest), distance, false};
}

int names(std::span<const char* const> list, char* out, std::uint32_t* size) {
  if (!size) return kInvalid;
  std::string all;
  for (const auto* name : list) all += (all.empty() ? "" : " ") + std::string(name);
  if (out && *size > all.size()) std::memcpy(out, all.c_str(), all.size() + 1);
  else if (out) return kInvalid;
  *size = std::uint32_t(all.size() + 1);
  return kSuccess;
}
}  // namespace

// The screen comes and goes with the game's activity.
void vrapi_visible(bool shown) {
  auto& s = vr();
  if (s.shown == shown) return;
  s.shown = shown;
  if (!s.mobile) return;
  if (shown) ++s.recentered;
  for (const int event : shown ? std::array{int(kVisible), int(kFocused)} : std::array{int(kUnfocused), int(kHidden)}) s.events.push_back(event);
}
int headset_pad() {
  Lock lock(g_lock);
  auto& s = vr();
  if (!s.mobile || !remote() || !s.passes_on) return 0;
  // A press lasts until it was read. Some games never read the remote: for them this is all there is.
  const auto now = now_ns();
  const bool alone = now - s.read > 500'000'000;
  const auto hands = alone ? rig().advance(now).hands : rig_at(now).hands;
  if (alone) rig().buttons_read();
  int out = 0;
  for (const auto& h : hands) {
    if (h.trigger > 0.5f || h.primary || h.stick_click) out |= 1;
    if (h.secondary || h.menu) out |= 2;
    if (std::hypot(h.stick.x, h.stick.y) > 0.6f) out |= std::abs(h.stick.x) > std::abs(h.stick.y) ? (h.stick.x < 0 ? 4 : 8) : (h.stick.y > 0 ? 16 : 32);
  }
  return out;
}
}  // namespace flat::phone

using namespace flat::phone;
using namespace flat::vrapi;
#define VRAPI(type) extern "C" __attribute__((visibility("default"))) type

// --- Beginning and end -----------------------------------------------------------------
VRAPI(const char*) vrapi_GetVersionString() { return "Pocket VR's VrApi, 1.1"; }
VRAPI(double) vrapi_GetTimeInSeconds() { return seconds(now_ns()); }
VRAPI(int) vrapi_Initialize(const Init* init) {
  if (!init) return -1;
  adapt_game();
  Lock lock(g_lock);
  auto& s = vr();
  s.ready = true;
  s.vulkan = init->graphics == kVulkan;
  s.early = init->major == 0 || init->minor < 16;
  PHONE_LOG("VrApi %d.%d.%d, %s%s", init->major, init->minor, init->patch, s.vulkan ? "Vulkan" : "OpenGL ES", s.early ? ", made for Gear VR" : "");
  return 0;
}
VRAPI(void) vrapi_LeaveVrMode(Mobile* mobile) {
  Lock lock(g_lock);
  auto& s = vr();
  if (!valid(mobile)) return;
  s.mobile = nullptr;
  set_playing(false);
  s.changed.notify_all();
}
VRAPI(void) vrapi_Shutdown() {
  Lock lock(g_lock);
  auto& s = vr();
  vrapi_LeaveVrMode(s.mobile);
  s.chains.clear();
  s.black = nullptr;
  s.compositor.reset();
  s.device = {};
  s.ready = false;
}
VRAPI(int) vrapi_CreateSystemVulkan(const SystemVulkan* device) {
  Lock lock(g_lock);
  if (!device) return kInvalid;
  vr().device = *device;
  vr().vulkan = true;
  return kSuccess;
}
VRAPI(void) vrapi_DestroySystemVulkan() {
  Lock lock(g_lock);
  if (!vr().vulkan) return;
  vr().compositor.reset();
  vr().device = {};
}
VRAPI(int) vrapi_GetInstanceExtensionsVulkan(char* out, std::uint32_t* size) { return names(kVulkanInstanceExtensions, out, size); }
VRAPI(int) vrapi_GetDeviceExtensionsVulkan(char* out, std::uint32_t* size) { return names(kVulkanDeviceExtensions, out, size); }

VRAPI(Mobile*) vrapi_EnterVrMode(const Mode* mode) {
  if (!mode) return nullptr;
  Lock lock(g_lock);
  auto& s = vr();
  const auto queue = mode->type == kModeVulkan ? reinterpret_cast<const ModeVulkan*>(mode)->queue : 0;
  auto context = EGLContext(mode->context);
  if (!context) context = eglGetCurrentContext();
  if (!connect(EGLDisplay(mode->display), context, queue)) {
    once("the game's graphics cannot be shared");
    return nullptr;
  }
  vrapi_LeaveVrMode(s.mobile);
  s.mobile = reinterpret_cast<Mobile*>(++s.entered);
  s.shown = false;
  s.space = 0;
  s.transform = kIdentity;
  s.waits = false;
  s.begun = true;
  s.last = {};
  s.told.clear();
  s.events.clear();
  s.asked[0] = s.asked[1] = true;
  set_playing(true);
  vrapi_visible(visible() || screen_is_coming());  // a game does this once its window is there, which may be before we hear of it
  return s.mobile;
}
VRAPI(int) vrapi_PollEvent(Event* out) {
  Lock lock(g_lock);
  if (!out) return kInvalid;
  auto& events = vr().events;
  out->type = kNothing;
  // Games read on until they are told there is no more.
  if (events.empty()) return kNoEvent;
  out->type = events.front();
  events.pop_front();
  return kSuccess;
}

// --- Frames ----------------------------------------------------------------------------
VRAPI(double) vrapi_GetPredictedDisplayTime(Mobile* mobile, long long index) {
  Lock lock(g_lock);
  return valid(mobile) ? seconds(display_time(Name(index))) : vrapi_GetTimeInSeconds();
}
VRAPI(int) vrapi_WaitFrame(Mobile* mobile, std::uint64_t index) {
  Lock lock(g_lock);
  auto& s = vr();
  if (!valid(mobile)) return kInvalid;
  s.waits = true;
  // The frame waited for before must have begun. One that never does holds the next only for a moment.
  s.changed.wait_for(lock, std::chrono::milliseconds(200), [&] { return s.begun || !valid(mobile); });
  if (!valid(mobile)) return kInvalid;
  s.begun = false;
  const auto at = s.beat.next();
  tell(index, at + 2 * Beat::period());
  lock.unlock();
  sleep_until(at);
  return kSuccess;
}
VRAPI(int) vrapi_BeginFrame(Mobile* mobile, std::uint64_t) {
  Lock lock(g_lock);
  if (!valid(mobile)) return kInvalid;
  vr().begun = true;
  vr().changed.notify_all();
  return kSuccess;
}
VRAPI(int) vrapi_SubmitFrame2(Mobile* mobile, const Frame* frame) {
  if (!frame || (frame->count && !frame->layers) || frame->count > 64) return kInvalid;
  return submit(mobile, frame->index, {frame->layers, frame->count});
}
VRAPI(void) vrapi_SubmitFrame(Mobile* mobile, const OldFrame* frame) {
  if (!frame || frame->count < 0 || frame->count > 4) return;
  std::array<Picture, 4> pictures{};
  std::array<const Layer*, 4> layers{};
  for (int i = 0; i < frame->count; ++i) {
    const auto& from = frame->layers[i];
    auto& to = pictures[std::size_t(i)];
    to.layer = {kPicture, std::uint32_t(from.flags), {from.color, from.color, from.color, from.color}, from.source, from.destination, nullptr};
    to.head = from.eye[0].head;
    for (int eye = 0; eye < 2; ++eye) to.eye[eye] = {from.eye[eye].chain, from.eye[eye].index, from.eye[eye].rays, from.eye[eye].rect};
    layers[std::size_t(i)] = &to.layer;
  }
  submit(mobile, Name(frame->index), std::span(layers).first(std::size_t(frame->count)));
}

// --- The head ---------------------------------------------------------------------------
VRAPI(Eyes) vrapi_GetPredictedTracking2(Mobile* mobile, double time) { return valid(mobile) ? eyes(time) : nobody(); }
VRAPI(Tracking) vrapi_GetPredictedTracking(Mobile* mobile, double time) {
  const auto all = vrapi_GetPredictedTracking2(mobile, time);
  return {all.status, all.head};
}
VRAPI(int) vrapi_SetTrackingSpace(Mobile* mobile, int space) {
  Lock lock(g_lock);
  if (!valid(mobile)) return kInvalid;
  vr().space = space;
  vr().transform = kIdentity;
  return kSuccess;
}
VRAPI(int) vrapi_GetTrackingSpace(Mobile*) { return vr().space; }
VRAPI(XrPosef) vrapi_LocateTrackingSpace(Mobile*, int space) {
  Lock lock(g_lock);
  return compose(inverse(origin()), base(space));
}
VRAPI(XrPosef) vrapi_GetTrackingTransform(Mobile*, int which) {
  Lock lock(g_lock);
  if (which == 1) return vr().transform;
  return which == 2 || which == 3 ? compose(inverse(base(vr().space)), base(which == 2 ? 0 : 1)) : kIdentity;
}
VRAPI(void) vrapi_SetTrackingTransform(Mobile*, XrPosef pose) {
  Lock lock(g_lock);
  // Only around the player's own axis: the horizon stays level.
  const auto q = normalized(pose.orientation);
  vr().transform = {about_y(std::atan2(2 * (q.w * q.y + q.x * q.z), 1 - 2 * (q.x * q.x + q.y * q.y))), pose.position};
}
VRAPI(void) vrapi_RecenterPose(Mobile* mobile) {
  Lock lock(g_lock);
  if (!valid(mobile)) return;
  vrapi_SetTrackingTransform(mobile, compose(inverse(base(vr().space)), rig_at(now_ns()).head));
  if (vr().space != 0) vr().transform.position.y = 0;
  ++vr().recentered;
}

// --- Images -----------------------------------------------------------------------------
VRAPI(Chain*) vrapi_CreateTextureSwapChain4(const Create* c) {
  return c ? make_chain(c->format, c->width, c->height, c->levels, c->faces, c->layers, c->count) : nullptr;
}
VRAPI(Chain*) vrapi_CreateTextureSwapChain3(int kind, std::int64_t format, int width, int height, int levels, int count) {
  return make_chain(format, width, height, levels, kind == 3 ? 6 : 1, kind == 2 ? 2 : 1, count);
}
// The first two knew formats by numbers of their own.
VRAPI(Chain*) vrapi_CreateTextureSwapChain2(int kind, int format, int width, int height, int levels, int count) {
  constexpr std::int64_t formats[]{0, GL_RGB565, GL_RGB5_A1, GL_RGBA4, GL_RGBA8, GL_SRGB8_ALPHA8, GL_RGBA16F,
                                   GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT24, GL_DEPTH24_STENCIL8, GL_RG16_EXT};
  return format > 0 && format < int(std::size(formats)) ? vrapi_CreateTextureSwapChain3(kind, formats[format], width, height, levels, count) : nullptr;
}
VRAPI(Chain*) vrapi_CreateTextureSwapChain(int kind, int format, int width, int height, int levels, bool buffered) {
  return vrapi_CreateTextureSwapChain2(kind, format, width, height, levels, buffered ? 3 : 1);
}
VRAPI(void) vrapi_DestroyTextureSwapChain(Chain* chain) {
  Lock lock(g_lock);
  vr().chains.erase(chain);
}
VRAPI(int) vrapi_GetTextureSwapChainLength(Chain* chain) {
  Lock lock(g_lock);
  return find(chain) ? int(chain->names.size()) : 0;
}
VRAPI(unsigned) vrapi_GetTextureSwapChainHandle(Chain* chain, int index) { return unsigned(image_name(chain, index)); }
VRAPI(VkImage) vrapi_GetTextureSwapChainBufferVulkan(Chain* chain, int index) { return VkImage(image_name(chain, index)); }
// Meta's plugin reads the answers without asking whether there were any.
VRAPI(int) vrapi_GetTextureSwapChainBufferFoveationVulkan(Chain*, int, VkImage* image, std::uint32_t* width, std::uint32_t* height) {
  if (image) *image = VK_NULL_HANDLE;
  if (width) *width = 0;
  if (height) *height = 0;
  return kUnsupported;
}
// Games of Gear VR's first years draw on textures of their own.
VRAPI(void) vrapi_SetTextureSwapChainHandle(Chain* chain, int index, unsigned texture) {
  Lock lock(g_lock);
  if (!find(chain) || !texture || index < 0 || !vr().compositor) return;
  auto& now = chain->given[index];  // some games say it every frame
  if (!now.images || now.texture != texture) now = {vr().compositor->adopt(texture, chain->cube), texture};
  if (!now.images) chain->given.erase(index);
}
VRAPI(int) vrapi_GetTextureSwapChainSamplerState(Chain* chain, Sampler* out) {
  Lock lock(g_lock);
  if (!find(chain) || !out) return kInvalid;
  *out = chain->sampler;
  return kSuccess;
}
VRAPI(int) vrapi_SetTextureSwapChainSamplerState(Chain* chain, const Sampler* state) {
  Lock lock(g_lock);
  if (!find(chain) || !state) return kInvalid;
  chain->sampler = *state;
  return kSuccess;
}
// Videos and Android's pages in the game's world.
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain(int width, int height) {
  Lock lock(g_lock);
  auto& s = vr();
  if (!connect(eglGetCurrentDisplay(), eglGetCurrentContext())) return nullptr;
  width = std::max(width, 1), height = std::max(height, 1);
  auto chain = std::make_unique<Chain>();
  chain->surface = s.compositor->create_surface(std::uint32_t(width), std::uint32_t(height), chain->images);
  if (chain->surface) {
    chain->names.push_back(0);
  } else {  // the game goes on, and the video is not seen
    once("a video or an Android page is not shown");
    chain->images.reset();
    chain->blind = std::make_unique<BlindSurface>(std::uint32_t(width), std::uint32_t(height));
    chain->surface = chain->blind->surface;
  }
  const auto out = chain.get();
  s.chains.emplace(out, std::move(chain));
  return out;
}
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain2(int width, int height, bool) { return vrapi_CreateAndroidSurfaceSwapChain(width, height); }
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain3(int width, int height, std::uint64_t) { return vrapi_CreateAndroidSurfaceSwapChain(width, height); }
VRAPI(jobject) vrapi_GetTextureSwapChainAndroidSurface(Chain* chain) {
  Lock lock(g_lock);
  return find(chain) ? chain->surface : nullptr;
}

// --- What the headset is -----------------------------------------------------------------
VRAPI(float) vrapi_GetSystemPropertyFloat(const Java*, int property) {
  const auto fov = rig().fov();
  const float x = 2 * fov.angleRight * 180 / kPi, y = 2 * fov.angleUp * 180 / kPi;
  switch (property) {
    case 4: return rig().get(Setting::refresh_rate);
    case 7: return vr().wide = true, vr().early ? std::max(x, y) : x;
    // A headset sees as far up as to the sides: a game that asks for this one alone means both.
    case 8: return vr().early || !vr().wide ? std::max(x, y) : y;
    // How long Back may be held to count as pressed, and how soon a second time makes two (seconds).
    case 13:
    case 14: return 0.25f;
    default: return once("an unknown number of the system", property), 0.f;
  }
}
VRAPI(int) vrapi_GetSystemPropertyInt(const Java*, int property) {
  const auto [width, height] = view_size();
  const int side = int(std::max(width, height));
  const bool square = vr().early;
  switch (property) {
    // The headset the game was made for, or a Quest 2: the last one that this system knew.
    case 0: return int(rig().get(Setting::headset)) == 1 ? 259 : int(rig().get(Setting::headset)) == 6 ? 64 : 320;
    // Samples for smooth edges: for both eyes at once, or not at all, as games draw them so.
    case 1: return vr().vulkan || gl_can("GL_OVR_multiview_multisampled_render_to_texture") ? 4 : 1;
    case 2: return 2 * int(width);
    case 3: return int(height);
    case 4: return int(rig().get(Setting::refresh_rate));
    case 5: return square ? side : int(width);
    case 6: return square ? side : int(height);
    case 7:
    case 8: return int(std::ceil(vrapi_GetSystemPropertyFloat(nullptr, property)));  // a little too much leaves no edge
    case 12: return 256;  // the same question in earlier versions: some Quest
    case 16:
    case 17: return 1;    // turning and moving are followed
    case 64: return 1;    // so many refresh rates
    case 128: return vr().vulkan || gl_can("GL_OVR_multiview2");  // both eyes at once
    case 129: return 1;   // sRGB images
    case 10:              // no region
    case 15:              // nor a better hand
    case 66:              // nor a list of formats
    case 130:             // nor foveation
    case 137:
    case 138: return 0;   // nor frames made up between the game's
    default: return once("an unknown fact of the system", property), 0;
  }
}
VRAPI(int) vrapi_GetSystemPropertyFloatArray(const Java*, int property, float* out, int room) {
  if (property != 65 || !out || room < 1) return 0;
  *out = rig().get(Setting::refresh_rate);
  return 1;
}
VRAPI(int) vrapi_GetSystemPropertyInt64Array(const Java*, int, std::int64_t*, int) { return 0; }
VRAPI(const char*) vrapi_GetSystemPropertyString(const Java*, int) { return ""; }
VRAPI(int) vrapi_GetSystemStatusInt(const Java*, int status) {
  Lock lock(g_lock);
  switch (status) {
    case 0:
    case 1: return 1;    // the headset is there, and worn
    case 13: return vr().recentered;
    case 130: return 1;  // the screen takes sRGB
    default: return 0;
  }
}
VRAPI(float) vrapi_GetSystemStatusFloat(const Java*, int status) { return status == 8 ? rig().get(Setting::refresh_rate) : 0; }
VRAPI(bool) vrapi_GetPropertyInt(const Java*, int property, int* out) {
  Lock lock(g_lock);
  if (!out) return false;
  // 24: the device used last, by the number it has in the list (vrapi_EnumerateInputDevices): the right one.
  *out = property == 24 ? (remote() ? 0 : bare_hands() ? 4 : 2) : vr().properties[property];
  return true;
}
VRAPI(void) vrapi_SetPropertyInt(const Java*, int property, int value) {
  Lock lock(g_lock);
  vr().properties[property] = value;
}
VRAPI(void) vrapi_SetPropertyFloat(const Java*, int, float) {}
VRAPI(int) vrapi_SetClockLevels(Mobile*, int, int) { return kSuccess; }
VRAPI(int) vrapi_SetPerfThread(Mobile*, int, std::uint32_t) { return kSuccess; }
VRAPI(int) vrapi_SetExtraLatencyMode(Mobile*, int) { return kSuccess; }
VRAPI(int) vrapi_SetDisplayRefreshRate(Mobile*, float) { return kSuccess; }
VRAPI(Color) vrapi_GetHmdColorDesc(Mobile*) { return {2, 0}; }  // Rec. 709
VRAPI(int) vrapi_SetClientColorDesc(Mobile*, const Color*) { return kSuccess; }
VRAPI(int) vrapi_UpdateFoveation(...) { return kUnsupported; }

// --- The room ----------------------------------------------------------------------------
VRAPI(int) vrapi_GetBoundaryGeometry(Mobile* mobile, std::uint32_t room, std::uint32_t* count, XrVector3f* out) {
  Lock lock(g_lock);
  if (!valid(mobile) || !count) return kInvalid;
  *count = out && room ? std::min(room, 4u) : 4;
  if (!out) return kSuccess;
  constexpr XrVector3f corners[]{{-kRoom, 0, -kRoom}, {kRoom, 0, -kRoom}, {kRoom, 0, kRoom}, {-kRoom, 0, kRoom}};
  for (std::uint32_t i = 0; i < std::min(room, 4u); ++i) out[i] = compose(inverse(origin()), {{0, 0, 0, 1}, corners[i]}).position;
  return kSuccess;
}
VRAPI(int) vrapi_GetBoundaryOrientedBoundingBox(Mobile* mobile, XrPosef* pose, XrVector3f* half) {
  Lock lock(g_lock);
  if (!valid(mobile) || !pose || !half) return kInvalid;
  *pose = inverse(origin());
  *half = {kRoom, 0, kRoom};
  return kSuccess;
}
VRAPI(int) vrapi_TestPointIsInBoundary(Mobile* mobile, XrVector3f point, bool* inside, Wall* out) {
  Lock lock(g_lock);
  if (!valid(mobile) || !inside) return kInvalid;
  *inside = true;
  if (out) *out = wall(point);
  return kSuccess;
}
VRAPI(int) vrapi_GetBoundaryTriggerState(Mobile* mobile, int device, Wall* out) {
  Lock lock(g_lock);
  if (!valid(mobile) || !out || device < 0 || device > 2) return kInvalid;
  const auto state = rig_at(now_ns());
  *out = wall(compose(inverse(origin()), device ? pointing(state.hands[std::size_t(device - 1)]) : state.head).position);
  return kSuccess;
}
VRAPI(int) vrapi_GetBoundaryVisible(Mobile*, bool* out) { return out ? (*out = false, kSuccess) : kInvalid; }
VRAPI(int) vrapi_RequestBoundaryVisible(Mobile*, bool) { return kSuccess; }

// --- The controllers ---------------------------------------------------------------------
VRAPI(int) vrapi_EnumerateInputDevices(Mobile* mobile, std::uint32_t index, Device* out) {
  Lock lock(g_lock);
  if (!valid(mobile) || !out) return kInvalid;
  if (index >= (remote() ? 1u : 2u)) return kNoDevice;
  if (bare_hands() && !remote()) *out = {kHand, index + 3};
  else *out = {kController, remote() ? 0 : index + 1};
  return kSuccess;
}
VRAPI(int) vrapi_GetInputDeviceCapabilities(Mobile* mobile, Device* device) {
  Lock lock(g_lock);
  if (!valid(mobile) || !device) return kInvalid;
  if (device->type == kHand && (device->id == 3 || device->id == 4)) {
    *reinterpret_cast<HandCapabilities*>(device) = {*device, device->id == 3 ? 1u : 2u, 15};
    return kSuccess;
  }
  const auto hand = hand_of(device->id);
  if (device->type != kController || !hand) return kNoDevice;
  const auto side = *hand ? kRight : kLeft;
  if (remote()) {
    Capabilities all{*device};
    all.can = kTurns | kMoves | side | (vr().early ? 0 : kGoModel | kHasPad);
    all.buttons = kA | kMenu | kBack;
    all.pad_x = all.pad_y = 300;
    all.pad_width = all.pad_height = 0.04f;
    std::memcpy(static_cast<void*>(device), &all, vr().early ? offsetof(Capabilities, shake_samples) : sizeof(all));  // it ended there at first
    return kSuccess;
  }
  auto& out = *reinterpret_cast<Capabilities*>(device);
  out = {*device};
  out.can = kTurns | kMoves | side | kTriggerValue | kGripValue | kShakes | kShakesInSteps | kHasStick | kTouchModel;
  out.buttons = kTrigger | kGrip | kStick | (*hand ? kA | kB : kX | kY | kMenu);
  out.shake_samples = 256;
  out.shake_milliseconds = 4;
  out.touches = kTouchTrigger | kTouchStick | kTouchRest | (*hand ? kTouchA | kTouchB : kTouchX | kTouchY);
  return kSuccess;
}
VRAPI(int) vrapi_GetCurrentInputState(Mobile* mobile, std::uint32_t id, State* state) {
  Lock lock(g_lock);
  if (!valid(mobile) || !state) return kInvalid;
  if (state->type == kHand && (id == 3 || id == 4)) {
    if (!bare_hands()) return kNoDevice;
    const auto& h = controller(int(id) - 3);
    auto& out = *reinterpret_cast<HandInput*>(state);
    out = {{kHand, vrapi_GetTimeInSeconds()}, {pinch(h)}, compose(inverse(origin()), h.aim), kPointerValid};
    if (out.pinch[0] > 0.7f) out.status |= kIndexPinches;
    if (id == 4) out.status |= kBetterHand;
    if (h.menu) out.status |= kMenuPinched;
    return kSuccess;
  }
  const auto hand = hand_of(id);
  if (state->type != kController || !hand || (bare_hands() && !remote())) return kNoDevice;
  Controller out{{kController, vrapi_GetTimeInSeconds()}};
  out.battery = 100;
  out.recentered = std::uint8_t(vr().recentered);
  if (remote()) read_early(out);
  else read_touch(*hand, out);
  std::memcpy(static_cast<void*>(state), &out, vr().early ? offsetof(Controller, trigger) : sizeof(out));
  return kSuccess;
}
VRAPI(int) vrapi_GetInputTrackingState(Mobile* mobile, std::uint32_t id, double at, Tracking* out) {
  Lock lock(g_lock);
  if (!valid(mobile) || !out) return kInvalid;
  const auto hand = hand_of(id);
  if (!hand) return kNoDevice;
  const auto time = when(at);
  const auto state = rig_at(time).hands[std::size_t(*hand)];
  *out = {kTracked, motion(pointing(state), state.linear, state.angular, time)};
  return kSuccess;
}
VRAPI(void) vrapi_RecenterInputPose(Mobile*, std::uint32_t) {}
VRAPI(int) vrapi_SetRemoteEmulation(Mobile*, bool on) {
  Lock lock(g_lock);
  if (vr().passes_on != on) PHONE_LOG("VrApi: the game wants presses %sas Android's touches", on ? "" : "no longer ");
  vr().passes_on = on;
  return kSuccess;
}
VRAPI(int) vrapi_SetHapticVibrationSimple(Mobile* mobile, std::uint32_t id, float strength) {
  const auto hand = hand_of(id);
  if (!valid(mobile) || !hand) return kInvalid;
  shake_hand(*hand, strength, 2'000'000'000);  // until it is stopped, but no longer than that
  return kSuccess;
}
VRAPI(int) vrapi_SetHapticVibrationBuffer(Mobile* mobile, std::uint32_t id, const Shaking* shaking) {
  const auto hand = hand_of(id);
  if (!valid(mobile) || !hand || !shaking) return kInvalid;
  const std::span steps(shaking->strengths, shaking->strengths ? shaking->count : 0);
  shake_hand(*hand, steps.empty() ? 0 : float(std::ranges::max(steps)) / 255, std::int64_t(steps.size()) * 4'000'000);
  return kSuccess;
}

// --- Bare hands --------------------------------------------------------------------------
// Its bones, by OpenXR's joints: the wrist twice, four of the thumb, three of each finger
// but four of the little one, and the five tips.
// The two tables are from Venture (https://github.com/Villagers654/Venture, GPL-3.0-or-later), src/runtime/xr/hands.h.
constexpr int kBoneJoint[24]{1, 1, 2, 2, 3, 4, 7, 8, 9, 12, 13, 14, 17, 18, 19, 21, 22, 23, 24, 5, 10, 15, 20, 25};
constexpr int kBoneParent[24]{-1, 0, 0, 2, 3, 4, 0, 6, 7, 0, 9, 10, 0, 12, 13, 0, 15, 16, 17, 5, 8, 11, 14, 18};
constexpr int kSkinned = 19;
// Its bones lie along X, OpenXR's along Z.
XrQuaternionf bone_turn(int hand) {
  constexpr float h = 0.70710678f;
  return hand ? XrQuaternionf{0, -h, 0, h} : XrQuaternionf{h, 0, -h, 0};
}
// A bone from its parent, turned that way.
XrPosef bone_pose(const Joints& joints, int bone, int hand) {
  const auto turn = bone_turn(hand), back = inverse(turn);
  auto pose = joints[std::size_t(kBoneJoint[bone])].pose;
  if (kBoneParent[bone] >= 0) pose = compose(inverse(joints[std::size_t(kBoneJoint[kBoneParent[bone]])].pose), pose);
  return {multiply(multiply(back, pose.orientation), turn), rotate(back, pose.position)};
}
VRAPI(int) vrapi_GetHandPose(Mobile* mobile, std::uint32_t id, double at, HandHeader* header) {
  Lock lock(g_lock);
  if (!valid(mobile) || !header || header->version != kHandVersion) return kInvalid;
  if (id != 3 && id != 4) return kNoDevice;
  const int hand = id == 4;
  auto& out = *reinterpret_cast<HandPose*>(header);
  out = {{kHandVersion, 0}};
  out.wanted_time = at;
  out.seen_time = vrapi_GetTimeInSeconds();
  out.scale = 1;
  if (!bare_hands()) return kSuccess;
  const auto joints = bare_hand(rig_at(when(at)).hands[std::size_t(hand)], hand);
  out.tracked = 1;
  out.root = compose(inverse(origin()), joints[XR_HAND_JOINT_WRIST_EXT].pose);
  out.root.orientation = multiply(out.root.orientation, bone_turn(hand));
  for (int bone = 0; bone < 24; ++bone) out.turns[bone] = bone ? bone_pose(joints, bone, hand).orientation : kIdentity.orientation;
  out.sure = 1;
  for (auto& finger : out.fingers_sure) finger = 1;
  return kSuccess;
}
VRAPI(int) vrapi_GetHandSkeleton(Mobile* mobile, int side, std::uint32_t* header) {
  if (!valid(mobile) || !header || *header != kHandVersion || side < 1 || side > 2) return kInvalid;
  const int hand = side - 1;
  const auto& joints = open_hand(hand);
  auto& out = *reinterpret_cast<HandSkeleton*>(header);
  out = {kHandVersion, 24, kSkinned};
  for (int bone = 0; bone < 24; ++bone) {
    out.poses[bone] = bone_pose(joints, bone, hand);
    out.parents[bone] = std::int16_t(kBoneParent[bone]);
    if (bone >= kSkinned) continue;
    // As far as the next joint of its finger.
    const int joint = kBoneJoint[bone];
    const auto end = joint == XR_HAND_JOINT_WRIST_EXT ? kIdentity : compose(inverse(joints[std::size_t(joint)].pose), joints[std::size_t(joint + 1)].pose);
    out.capsule[bone] = {std::int16_t(bone), {{}, rotate(inverse(bone_turn(hand)), end.position)}, joints[std::size_t(joint)].radius};
  }
  return kSuccess;
}
VRAPI(int) vrapi_GetHandMesh(Mobile* mobile, int side, std::uint32_t* header) {
  if (!valid(mobile) || !header || *header != kHandVersion || side < 1 || side > 2) return kInvalid;
  const int hand = side - 1;
  const auto& mesh = hand_mesh(hand);
  auto& out = *reinterpret_cast<HandSurface*>(header);
  std::memset(static_cast<void*>(&out), 0, sizeof(out));
  out.version = kHandVersion;
  out.vertices = std::uint32_t(mesh.vertices.size());
  out.indices = std::uint32_t(mesh.indices.size());
  if (mesh.vertices.size() > std::size(out.position) || mesh.indices.size() > std::size(out.index)) return kUnsupported;
  const auto back = inverse(bone_turn(hand));
  for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
    const auto& v = mesh.vertices[i];
    out.position[i] = rotate(back, v.position);
    out.normal[i] = rotate(back, v.normal);
    out.uv[i] = {v.uv.x, v.uv.y};
    // The palm's bones move with the wrist: only the thumb's and the little finger's are bones here.
    int bone = 0;
    for (int k = kSkinned - 1; k > 0; --k)
      if (kBoneJoint[k] == v.joint) bone = k;
    out.bones[i][0] = std::int16_t(bone);
    out.weights[i] = {1, 0, 0, 0};
  }
  std::ranges::copy(mesh.indices, out.index);
  return kSuccess;
}
// The names of their first version.
VRAPI(int) vrapi_HandGetPose(Mobile* mobile, std::uint32_t id, double at, HandHeader* out) { return vrapi_GetHandPose(mobile, id, at, out); }
VRAPI(int) vrapi_HandGetSkeleton(Mobile* mobile, std::uint32_t id, std::uint32_t* out) { return vrapi_GetHandSkeleton(mobile, int(id) - 2, out); }
VRAPI(int) vrapi_HandGetMesh(Mobile* mobile, std::uint32_t id, std::uint32_t* out) { return vrapi_GetHandMesh(mobile, int(id) - 2, out); }
VRAPI(int) vrapi_GetSkeletonForHand(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandSkeleton(mobile, side, out); }
VRAPI(int) vrapi_GetMeshForHand(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandMesh(mobile, side, out); }
// Some of its versions forgot to say that these are C.
VRAPI(int) _Z17vrapi_GetHandPoseP9ovrMobilejdP18ovrHandPoseHeader_(Mobile* mobile, std::uint32_t id, double at, HandHeader* out) { return vrapi_GetHandPose(mobile, id, at, out); }
VRAPI(int) _Z21vrapi_GetHandSkeletonP9ovrMobile14ovrHandedness_P22ovrHandSkeletonHeader_(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandSkeleton(mobile, side, out); }
VRAPI(int) _Z17vrapi_GetHandMeshP9ovrMobile14ovrHandedness_P18ovrHandMeshHeader_(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandMesh(mobile, side, out); }
VRAPI(int) _Z17vrapi_HandGetPoseP9ovrMobilejdP18ovrHandPoseHeader_(Mobile* mobile, std::uint32_t id, double at, HandHeader* out) { return vrapi_GetHandPose(mobile, id, at, out); }
VRAPI(int) _Z21vrapi_HandGetSkeletonP9ovrMobilejP22ovrHandSkeletonHeader_(Mobile* mobile, std::uint32_t id, std::uint32_t* out) { return vrapi_HandGetSkeleton(mobile, id, out); }
VRAPI(int) _Z17vrapi_HandGetMeshP9ovrMobilejP18ovrHandMeshHeader_(Mobile* mobile, std::uint32_t id, std::uint32_t* out) { return vrapi_HandGetMesh(mobile, id, out); }
VRAPI(int) _Z24vrapi_GetSkeletonForHandP9ovrMobile14ovrHandedness_P22ovrHandSkeletonHeader_(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandSkeleton(mobile, side, out); }
VRAPI(int) _Z20vrapi_GetMeshForHandP9ovrMobile14ovrHandedness_P18ovrHandMeshHeader_(Mobile* mobile, int side, std::uint32_t* out) { return vrapi_GetHandMesh(mobile, side, out); }

// --- The headset's own screens, which a phone does not have --------------------------------
VRAPI(bool) vrapi_ShowSystemUI(const Java*, int) { return false; }
VRAPI(bool) vrapi_ShowSystemUIWithExtra(const Java*, int, const char*) { return false; }
VRAPI(void) vrapi_ReturnToHome(const Java*) {}
VRAPI(void) vrapi_ShowFatalError(const Java*, const char* title, const char* message, const char*, unsigned) {
  PHONE_WARN("the game gives up: %s: %s", title ? title : "", message ? message : "");
}
VRAPI(int) vrapi_AnchorKeyboardOverlay(...) { return kUnsupported; }

// --- Names that must be there -------------------------------------------------------------
// Android refuses a whole library for one it does not find. What these do, few headsets had.
#define NONE(name) VRAPI(int) name(...) { return kUnsupported; }
NONE(vrapi_BeginCaptureSection) NONE(vrapi_BodyConfigBodyTracking) NONE(vrapi_BodyConfigHandTracking) NONE(vrapi_BodyGetPose)
NONE(vrapi_BodyGetSkeleton) NONE(vrapi_BodyGetState) NONE(vrapi_BodyOverridePoseInputs) NONE(vrapi_BodyRequestCalibration)
NONE(vrapi_BodySetOffsetPoseInputs) NONE(vrapi_CaptureScalar) NONE(vrapi_CloseKeyboardOverlay)
NONE(vrapi_CreateTextureSwapChainCrossProcess) NONE(vrapi_EndCaptureSection) NONE(vrapi_EnumerateSupportedTrackedObjectTypes)
NONE(vrapi_EnumerateSupportedTrackedObjectTypes_V1) NONE(vrapi_GetCurrentInputState2) NONE(vrapi_GetFrameMetric)
NONE(vrapi_GetBodyPose) NONE(vrapi_GetBodySkeleton) NONE(vrapi_GetPredictedTracking3) NONE(vrapi_SendTrexTestCommand) NONE(vrapi_SetAADTLutData)
NONE(vrapi_SetAndroidSurfaceParameters) NONE(vrapi_SetHapticVibrationBufferChannel) NONE(vrapi_ShowKeyboardOverlay)
NONE(vrapi_StartTrackingObjectType) NONE(vrapi_StartTrackingObjectType_V1) NONE(vrapi_StopTrackingObjectType)
NONE(vrapi_StopTrackingObjectType_V1) NONE(vrapi_SubmitFrame2_temp) NONE(vrapi_UpdateHmdInfo)
NONE(vrapi_temp_CreateSpatialAnchorSpace) NONE(vrapi_temp_DestroySpace) NONE(vrapi_temp_EraseSpace)
NONE(vrapi_temp_GetSpaceType) NONE(vrapi_temp_GetSpaceUuid) NONE(vrapi_temp_LoadSpace) NONE(vrapi_temp_LocalizeSpace)
NONE(vrapi_temp_LocateSpace) NONE(vrapi_temp_QuerySpaces) NONE(vrapi_temp_SaveSpace)
// A game's library shows by one of these how new a version it needs.
#define LEVEL(tens) \
  void VRAPI_LOADER_API_LEVEL_V##tens##0() {} void VRAPI_LOADER_API_LEVEL_V##tens##1() {} void VRAPI_LOADER_API_LEVEL_V##tens##2() {} \
  void VRAPI_LOADER_API_LEVEL_V##tens##3() {} void VRAPI_LOADER_API_LEVEL_V##tens##4() {} void VRAPI_LOADER_API_LEVEL_V##tens##5() {} \
  void VRAPI_LOADER_API_LEVEL_V##tens##6() {} void VRAPI_LOADER_API_LEVEL_V##tens##7() {} void VRAPI_LOADER_API_LEVEL_V##tens##8() {} \
  void VRAPI_LOADER_API_LEVEL_V##tens##9() {}
#pragma GCC visibility push(default)
LEVEL(1) LEVEL(2) LEVEL(3)
#pragma GCC visibility pop
// The headset's own switches for developers: none is set.
extern "C" __attribute__((visibility("default"))) const char* ovr_GetLocalPreferenceValueForKey(const char*, const char* unset) { return unset; }
extern "C" __attribute__((visibility("default"))) void ovr_SetLocalPreferenceValueForKey(const char*, const char*) {}

// SPDX-License-Identifier: GPL-3.0-or-later
// Quest's VR system before OpenXR (vrapi.h), on the same head, hands and screen
// as the OpenXR runtime. Games reach it by the name libvrapi.so (old_names.cpp).
#include "phone/vrapi.h"

#include "phone/math.h"
#include "phone/runtime.h"
#include "phone/surface.h"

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
  std::int64_t shaking[2]{};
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
  PHONE_LOG("VrApi: %d images of %dx%dx%d, format 0x%llx", count, width, height, layers, static_cast<long long>(format));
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

class Layers {
 public:
  explicit Layers(std::span<const Layer* const> all) : project_(rig().fov()) {
    // The picture is what the game drew: the others are seen from where it drew it.
    for (const auto* layer : all)
      if (layer && layer->type == kPicture && !(layer->flags & kWithHead)) {
        eye_ = normal(reinterpret_cast<const Picture*>(layer)->head.pose);
        placed_ = true;
        break;
      }
    if (!placed_) eye_ = compose(inverse(origin()), rig_at(now_ns()).head);
    for (const auto* layer : all)
      if (layer) add(*layer);
  }
  std::vector<Draw> draws;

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
      if (!draw_.blend && draws.empty()) return false;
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
        return add_flat(layer, l.head, l.eye[0]);
      }
      case kCylinder: return add_cylinder(reinterpret_cast<const Curved&>(layer));
      case kSphere: return add_sphere(reinterpret_cast<const Sphere&>(layer));
      case kIcon: return add_icon(reinterpret_cast<const Icon&>(layer));
      default: once("a layer that is not shown, of type", layer.type);
    }
  }
  XrPosef seen(const Layer& layer, const Motion& head) const {
    return layer.flags & kWithHead ? kIdentity : compose(inverse(eye_), normal(head.pose));
  }

  // A plane. Its rays give (s, t, q), where s/q and t/q are the image's: turned
  // round, a point of the image gives a ray, whose length keeps the perspective.
  template <class Eye>
  void add_flat(const Layer& layer, const Motion& head, const Eye& eye) {
    if (!start(layer, eye.chain, eye.index)) return;
    const auto turn = seen(layer, head).orientation;
    const auto ray_row = [&](int i) {
      const auto& m = eye.rays.m[i];
      return Vec{m[0], m[1], m[2] - m[3]};
    };
    const vrapi::Rect& r = eye.rect;
    if (const auto ray = undo(ray_row(0), ray_row(1), ray_row(2))) {
      const float size = 1 / std::max({length((*ray)(r.x, r.y, 1)), length((*ray)(r.x + r.width, r.y + r.height, 1)), 1e-6f});
      add_grid(1, 1, project_, {r.x, r.y, r.x + r.width, r.y + r.height}, [&](float s, float t) {
        return rotate(turn, (*ray)(r.x + r.width * s, r.y + r.height * t, 1) * size);
      }, draw_.triangles);
    } else {  // every ray gives one point: a colour over everything, as games fade
      const float u = r.x + r.width / 2, v = r.y + r.height / 2;
      add_grid(1, 1, project_, {u, v, u, v}, [&](float s, float t) {
        return Vec{project_.left + (project_.right - project_.left) * s, project_.down + (project_.up - project_.down) * t, -1};
      }, draw_.triangles);
    }
    finish();
  }
  // Turns a point of the image into one of the layer, before its scale and offset.
  struct Place {
    float scale_x, scale_y, x, y;
    explicit Place(const Matrix& m) : scale_x(m.m[0][0]), scale_y(m.m[1][1]), x(m.m[0][2]), y(m.m[1][2]) {}
    bool valid() const { return scale_x != 0 && scale_y != 0; }
  };
  // Half a turn is one image wide, a unit of height one image high, and the
  // middle is ahead. Images begin at the bottom in OpenGL, at the top in Vulkan.
  void add_cylinder(const Curved& layer) {
    const auto& eye = layer.eye[0];
    const Place place(eye.place);
    if (!place.valid() || !start(layer.layer, eye.chain, eye.index)) return;
    Vec rows[]{row(eye.rays, 0), row(eye.rays, 1), row(eye.rays, 2)};
    float middle = eye.rays.m[1][3];
    if (dot(rows[0], cross(rows[1], rows[2])) < 0) rows[1] = rows[1] * -1, middle = -middle;  // a mirrored one is shown upright
    const auto point = undo(rows[0], rows[1], rows[2]);
    if (!point) return;
    const auto pose = seen(layer.layer, layer.head);
    const auto& r = eye.rect;
    const float up = vr().vulkan ? -1 : 1;
    add_grid(32, 1, project_, {r.x, r.y, r.x + r.width, r.y + r.height}, [&](float s, float t) {
      const float angle = ((r.x + r.width * s - place.x) / place.scale_x - 0.5f) * kPi;
      const float height = up * ((r.y + r.height * t - place.y) / place.scale_y - 0.5f);
      const Vec p = (*point)(std::sin(angle) - eye.rays.m[0][3], height - middle, -std::cos(angle) - eye.rays.m[2][3]);
      return pose.position + rotate(pose.orientation, p);
    }, draw_.triangles);
    finish();
  }
  // The whole turn is one image wide and half a turn, from pole to pole, one image high.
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
    const float upward = vr().vulkan ? -1 : 1;
    add_grid(48, 24, project_, {s0 * place.scale_x + place.x, t0 * place.scale_y + place.y, s1 * place.scale_x + place.x, t1 * place.scale_y + place.y},
             [&](float s, float t) {
               const float across = (s0 + (s1 - s0) * s - 0.5f) * 2 * kPi, up = upward * (t0 + (t1 - t0) * t - 0.5f) * kPi;
               return rotate(turn, (*point)(std::cos(up) * std::sin(across), std::sin(up), -std::cos(up) * std::cos(across)));
             }, draw_.triangles);
    finish();
  }
  void add_icon(const Icon& icon) {
    if (reinterpret_cast<std::uintptr_t>(icon.chain) <= 2 || icon.scale <= 0 || !start(icon.layer, icon.chain, icon.index)) return;
    const auto turn = about({0, 0, 1}, float(std::remainder(seconds(now_ns()) * icon.speed, 2 * double(kPi))));
    add_grid(1, 1, project_, {0, 0, 1, 1}, [&](float s, float t) {
      const float up = vr().vulkan ? 0.5f - t : t - 0.5f;
      return rotate(turn, {(s - 0.5f) * 2 / icon.scale, up * 2 / icon.scale, 0}) + Vec{0, 0, -1};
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
  {
    Lock lock(g_lock);
    if (!valid(mobile)) return kInvalid;
    draws = std::move(Layers(layers).draws);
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
  if (compositor && !draws.empty() && visible()) {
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
    s.input = rig().advance(now_ns());
    rig().buttons_read();
    s.asked[0] = s.asked[1] = false;
  }
  s.asked[hand] = true;
  return s.input.hands[std::size_t(hand)];
}
// This system gives a controller by the way it points. OpenXR's grip leans back from
// that by 60 degrees, and lies a little behind and below.
XrPosef pointing(const HandState& hand) { return compose(hand.grip, {about_x(-kPi / 3), {0, -0.0196f, -0.046f}}); }
std::optional<int> hand_of(std::uint32_t id) { return id == 1 || id == 2 ? std::optional(int(id) - 1) : std::nullopt; }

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
  out.buttons = on(h.primary, right ? kA : kX) | on(h.secondary, right ? kB : kY) | on(h.stick_click, kStick) | on(h.menu, kMenu) |
                on(h.trigger > 0.55f, kTrigger) | on(h.squeeze > 0.55f, kGrip);
  // As in components.cpp: a finger rests on a button by pressing it.
  out.touches = on(h.trigger > 0, kTouchTrigger) | on(pushed || h.stick_click, kTouchStick) | on(h.primary, right ? kTouchA : kTouchX) |
                on(h.secondary, right ? kTouchB : kTouchY) | on(h.squeeze > 0.5f && !h.primary && !h.secondary, kTouchRest);
}

void shake_hand(int hand, float strength, std::int64_t duration) {
  Lock lock(g_lock);
  auto& until = vr().shaking[hand];
  const auto now = now_ns();
  if (strength <= 0) {
    if (until > now) vibrate(0, 0);
    until = 0;
    return;
  }
  // Games of this time say so every frame for as long as it lasts.
  if (until - now > duration / 2) return;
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
}  // namespace flat::phone

using namespace flat::phone;
using namespace flat::vrapi;
#define VRAPI(type) extern "C" __attribute__((visibility("default"))) type

// --- Beginning and end -----------------------------------------------------------------
VRAPI(const char*) vrapi_GetVersionString() { return "FlatPlay's VrApi, 1.1"; }
VRAPI(double) vrapi_GetTimeInSeconds() { return seconds(now_ns()); }
VRAPI(int) vrapi_Initialize(const Init* init) {
  if (!init) return -1;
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
  vrapi_visible(visible());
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
  if (!frame || (frame->count && !frame->layers) || frame->count > 16) return kInvalid;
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
VRAPI(Eyes) vrapi_GetPredictedTracking2(Mobile* mobile, double time) { return valid(mobile) ? eyes(time) : Eyes{}; }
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
VRAPI(int) vrapi_GetTextureSwapChainBufferFoveationVulkan(Chain*, int, VkImage*, std::uint32_t*, std::uint32_t*) { return kUnsupported; }
VRAPI(void) vrapi_SetTextureSwapChainHandle(Chain*, int, unsigned) { once("a game's own image as a layer"); }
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
// Android views and videos in the game's world: not yet.
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain(int, int) { return once("a video or an Android view as a layer"), nullptr; }
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain2(int, int, bool) { return vrapi_CreateAndroidSurfaceSwapChain(0, 0); }
VRAPI(Chain*) vrapi_CreateAndroidSurfaceSwapChain3(int, int, std::uint64_t) { return vrapi_CreateAndroidSurfaceSwapChain(0, 0); }
VRAPI(jobject) vrapi_GetTextureSwapChainAndroidSurface(Chain*) { return nullptr; }

// --- What the headset is -----------------------------------------------------------------
VRAPI(float) vrapi_GetSystemPropertyFloat(const Java*, int property) {
  const auto fov = rig().fov();
  const float x = 2 * fov.angleRight * 180 / kPi, y = 2 * fov.angleUp * 180 / kPi;
  switch (property) {
    case 4: return rig().get(Setting::refresh_rate);
    case 7: return vr().early ? std::max(x, y) : x;
    case 8: return vr().early ? std::max(x, y) : y;
    default: return once("an unknown number of the system", property), 0.f;
  }
}
VRAPI(int) vrapi_GetSystemPropertyInt(const Java*, int property) {
  const auto [width, height] = view_size();
  const int side = int(std::max(width, height));
  const bool square = vr().early;
  switch (property) {
    case 0: return 320;  // a Quest 2: the last headset that all versions of this system knew
    // Samples for smooth edges: for both eyes at once, or not at all, as games draw them so.
    case 1: return vr().vulkan || gl_can("GL_OVR_multiview_multisampled_render_to_texture") ? 4 : 1;
    case 2: return 2 * int(width);
    case 3: return int(height);
    case 4: return int(rig().get(Setting::refresh_rate));
    case 5: return square ? side : int(width);
    case 6: return square ? side : int(height);
    case 7:
    case 8: return int(vrapi_GetSystemPropertyFloat(nullptr, property));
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
  *out = property == 24 ? 2 : vr().properties[property];  // 24: the hand used last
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
  if (index >= (vr().early ? 1u : 2u)) return kNoDevice;
  *out = {kController, vr().early ? 2 : index + 1};
  return kSuccess;
}
VRAPI(int) vrapi_GetInputDeviceCapabilities(Mobile* mobile, Device* device) {
  Lock lock(g_lock);
  if (!valid(mobile) || !device) return kInvalid;
  const auto hand = hand_of(device->id);
  if (device->type != kController || !hand) return kNoDevice;
  auto& out = *reinterpret_cast<Capabilities*>(device);
  out = {*device};
  const auto side = *hand ? kRight : kLeft;
  if (vr().early) {
    out.can = kTurns | kMoves | side;
    out.buttons = kA | kMenu | kBack;
    out.pad_x = out.pad_y = 300;
    out.pad_width = out.pad_height = 0.04f;
    return kSuccess;
  }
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
  const auto hand = hand_of(id);
  if (state->type != kController || !hand) return kNoDevice;
  auto& out = *reinterpret_cast<Controller*>(state);
  out = {{kController, vrapi_GetTimeInSeconds()}};
  out.battery = 100;
  out.recentered = std::uint8_t(vr().recentered);
  if (vr().early) read_early(out);
  else read_touch(*hand, out);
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
VRAPI(int) vrapi_SetRemoteEmulation(Mobile*, bool) { return kSuccess; }
VRAPI(int) vrapi_SetHapticVibrationSimple(Mobile* mobile, std::uint32_t id, float strength) {
  const auto hand = hand_of(id);
  if (!valid(mobile) || !hand) return kInvalid;
  shake_hand(*hand, strength, 100'000'000);
  return kSuccess;
}
VRAPI(int) vrapi_SetHapticVibrationBuffer(Mobile* mobile, std::uint32_t id, const Shaking* shaking) {
  const auto hand = hand_of(id);
  if (!valid(mobile) || !hand || !shaking) return kInvalid;
  const std::span steps(shaking->strengths, shaking->strengths ? shaking->count : 0);
  shake_hand(*hand, steps.empty() ? 0 : float(std::ranges::max(steps)) / 255, std::int64_t(steps.size()) * 4'000'000);
  return kSuccess;
}
// Bare hands: the phone stands in for a headset with controllers.
VRAPI(int) vrapi_GetHandPose(Mobile*, std::uint32_t, double, void*) { return kNoDevice; }
VRAPI(int) vrapi_GetHandSkeleton(Mobile*, int, void*) { return kUnsupported; }
VRAPI(int) vrapi_GetHandMesh(Mobile*, int, void*) { return kUnsupported; }
// Some of its versions forgot to say that these are C.
VRAPI(int) _Z17vrapi_GetHandPoseP9ovrMobilejdP18ovrHandPoseHeader_(Mobile*, std::uint32_t, double, void*) { return kNoDevice; }
VRAPI(int) _Z21vrapi_GetHandSkeletonP9ovrMobile14ovrHandedness_P22ovrHandSkeletonHeader_(Mobile*, int, void*) { return kUnsupported; }
VRAPI(int) _Z17vrapi_GetHandMeshP9ovrMobile14ovrHandedness_P18ovrHandMeshHeader_(Mobile*, int, void*) { return kUnsupported; }

// --- The headset's own screens, which a phone does not have --------------------------------
VRAPI(bool) vrapi_ShowSystemUI(const Java*, int) { return false; }
VRAPI(bool) vrapi_ShowSystemUIWithExtra(const Java*, int, const char*) { return false; }
VRAPI(void) vrapi_ReturnToHome(const Java*) {}
VRAPI(void) vrapi_ShowFatalError(const Java*, const char* title, const char* message, const char*, unsigned) {
  PHONE_WARN("the game gives up: %s: %s", title ? title : "", message ? message : "");
}
VRAPI(int) vrapi_AnchorKeyboardOverlay(...) { return kUnsupported; }

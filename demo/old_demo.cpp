// SPDX-License-Identifier: GPL-3.0-or-later
// demo.cpp's scene for Quest's older VR system (app/cpp/phone/vrapi.h), in the way
// its games are made: images before VR begins, a frame loop that paces itself by
// submitting, panels as flat layers described by rays, and one curved panel. Linked
// to libvrapi.so alone, as they are.
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <dlfcn.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <thread>
#include <vector>

#include "phone/math.h"
#include "phone/vrapi.h"

namespace {
using namespace flat::phone;
using namespace flat::vrapi;
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "FlatDemo", __VA_ARGS__)
#define CHECK(expr)                                 \
  do {                                              \
    if (!(expr)) {                                  \
      LOG("failed: %s (line %d)", #expr, __LINE__); \
      return false;                                 \
    }                                               \
  } while (0)

extern "C" {
int vrapi_Initialize(const Init*);
void vrapi_Shutdown();
Mobile* vrapi_EnterVrMode(const Mode*);
void vrapi_LeaveVrMode(Mobile*);
int vrapi_GetSystemPropertyInt(const Java*, int);
float vrapi_GetSystemPropertyFloat(const Java*, int);
Chain* vrapi_CreateTextureSwapChain3(int, std::int64_t, int, int, int, int);
int vrapi_GetTextureSwapChainLength(Chain*);
unsigned vrapi_GetTextureSwapChainHandle(Chain*, int);
double vrapi_GetPredictedDisplayTime(Mobile*, long long);
Eyes vrapi_GetPredictedTracking2(Mobile*, double);
int vrapi_SetTrackingSpace(Mobile*, int);
int vrapi_SubmitFrame2(Mobile*, const Frame*);
int vrapi_PollEvent(Event*);
int vrapi_EnumerateInputDevices(Mobile*, std::uint32_t, Device*);
int vrapi_GetInputDeviceCapabilities(Mobile*, Device*);
int vrapi_GetCurrentInputState(Mobile*, std::uint32_t, State*);
int vrapi_GetInputTrackingState(Mobile*, std::uint32_t, double, Tracking*);
int vrapi_SetHapticVibrationSimple(Mobile*, std::uint32_t, float);
}

struct Colour { float r, g, b; };
struct Square { float x0, y0, x1, y1; Colour colour; };  // clip coordinates
GLuint g_framebuffer;

struct {
  bool looked = false;
  // Some emulators draw both eyes into the first one's picture: the tests have to know.
  void look(GLuint texture) {
    if (std::exchange(looked, true)) return;
    std::uint8_t c[4]{};
    glBindFramebuffer(GL_FRAMEBUFFER, g_framebuffer);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, 0);
    glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    LOG("the left eye's own picture starts with %d %d %d", c[0], c[1], c[2]);
  }
} g_first;

constexpr int kSide = 100;  // from here on `layer` is a side of a cube
bool draw(unsigned texture, int layer, int width, int height, Colour background, const std::vector<Square>& squares) {
  glBindFramebuffer(GL_FRAMEBUFFER, g_framebuffer);
  if (layer >= kSide) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GLenum(GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer - kSide), texture, 0);
  else if (layer < 0) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  else glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, 0, layer);
  CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(background.r, background.g, background.b, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_SCISSOR_TEST);
  for (const auto& s : squares) {
    const auto at = [](float v, int size) { return std::clamp(int((v + 1) / 2 * size), 0, size); };
    const int x = at(s.x0, width), y = at(s.y0, height);
    glScissor(x, y, at(s.x1, width) - x, at(s.y1, height) - y);
    glClearColor(s.colour.r, s.colour.g, s.colour.b, 1);
    glClear(GL_COLOR_BUFFER_BIT);
  }
  CHECK(glGetError() == GL_NO_ERROR);
  return true;
}

Vec axis(const XrPosef& pose, Vec v) { return rotate(pose.orientation, v); }
void set_row(Matrix& m, int i, Vec v, float w = 0) { m.m[i][0] = v.x, m.m[i][1] = v.y, m.m[i][2] = v.z, m.m[i][3] = w; }
// The rays that a panel's image covers, seen from the head: across and up are half its sides.
Matrix panel_rays(const XrPosef& head, Vec centre, Vec across, Vec up) {
  const auto to_eye = inverse(head);
  const Vec c = compose(to_eye, {{0, 0, 0, 1}, centre}).position, r = axis(to_eye, across), u = axis(to_eye, up);
  Vec n = normalized(cross(r, u));
  if (dot(n, c) > 0) n = n * -1;  // towards the eye
  const auto along = [&](Vec a) { return (a * dot(c, n) - n * dot(c, a)) * (-0.5f / dot(a, a)) - n * 0.5f; };
  Matrix m{};
  set_row(m, 0, along(r));
  set_row(m, 1, along(u));
  set_row(m, 2, n * -1);
  m.m[3][3] = 1;
  return m;
}
// A curved panel around the point `centre`: the rays in its own measure.
Matrix curve_rays(const XrPosef& head, Vec centre, float radius, float height) {
  const Vec x = axis(head, {1, 0, 0}), y = axis(head, {0, 1, 0}), z = axis(head, {0, 0, 1}), p = head.position - centre;
  Matrix m{};
  set_row(m, 0, Vec{x.x, y.x, z.x} * (1 / radius), p.x / radius);
  set_row(m, 1, Vec{x.y, y.y, z.y} * (1 / height), p.y / height);
  set_row(m, 2, Vec{x.z, y.z, z.z} * (1 / radius), p.z / radius);
  m.m[3][3] = 1;
  return m;
}

std::atomic<ANativeWindow*> g_window;
std::atomic_bool g_front, g_stop;

// Its manifest says that it was made for Android 6. That one let all of this pass; Android ends a newer program for the first two.
bool older_rules() {
  pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  for (int i = 0; i < 2; ++i) CHECK(pthread_mutex_lock(&lock) == 0 && pthread_mutex_unlock(&lock) == 0 && pthread_mutex_destroy(&lock) == 0);
  constexpr auto nothing = [](void*) -> void* { return nullptr; };
  pthread_t one, other;
  // A new thread of the phone's may have got the name of one that is gone, and answers to it then: one of ten times is enough.
  bool heard = false;
  for (int i = 0; i < 10 && !heard; ++i) {
    CHECK(pthread_create(&one, nullptr, nothing, nullptr) == 0 && pthread_join(one, nullptr) == 0);
    heard = pthread_kill(one, 0) == ESRCH && pthread_join(one, nullptr) == ESRCH;
  }
  CHECK(heard);
  heard = false;
  for (int i = 0; i < 10 && !heard; ++i) {
    CHECK(pthread_create(&other, nullptr, nothing, nullptr) == 0 && pthread_detach(other) == 0);
    usleep(50'000);
    heard = pthread_setname_np(other, "gone") == ESRCH && pthread_detach(other) == ESRCH;
  }
  CHECK(heard);
  for (int i = 0; i < 20; ++i) {  // a new one mostly gets the name of the last, and is not taken for it
    static sem_t enough;
    CHECK(sem_init(&enough, 0, 0) == 0 && pthread_create(&one, nullptr, nothing, nullptr) == 0 && pthread_join(one, nullptr) == 0);
    CHECK(pthread_create(&other, nullptr, [](void*) -> void* { return sem_wait(&enough), nullptr; }, nullptr) == 0);
    CHECK(pthread_kill(other, 0) == 0 && sem_post(&enough) == 0 && pthread_join(other, nullptr) == 0);
  }
  static sem_t bell;
  static std::atomic<int> woken{1};
  struct sigaction wake{};
  wake.sa_handler = [](int) {};
  CHECK(sem_init(&bell, 0, 0) == 0 && sigaction(SIGUSR2, &wake, nullptr) == 0);
  CHECK(pthread_create(&one, nullptr, [](void*) -> void* { return woken = sem_wait(&bell), nullptr; }, nullptr) == 0);
  usleep(100'000);
  CHECK(pthread_kill(one, SIGUSR2) == 0);
  usleep(100'000);
  CHECK(woken == 1 && sem_post(&bell) == 0 && pthread_join(one, nullptr) == 0 && woken == 0);
  LOG("the rules of its age hold");
  return true;
}

// What plug-ins of that time took from the headset's library besides VR (old_names.txt).
bool old_names() {
  void* library = dlopen("libvrapi.so", RTLD_NOW);
  for (const char* name : {"_ZNSt16bad_array_lengthD1Ev", "_ZNSt12length_errorD1Ev", "_ZTVSt13runtime_error", "__cxa_guard_acquire", "_Unwind_Resume"})
    if (!library || !dlsym(library, name)) return LOG("failed: libvrapi.so lacks %s", name), false;
  return true;
}

bool play(ANativeActivity* activity) {
  Java java{activity->vm, nullptr, activity->clazz};
  activity->vm->AttachCurrentThread(&java.env, nullptr);
  const Init init{1, 1, 1, 35, 0, 0x10300, java};
  // An emulator's ARM layer loads the game's library by a way of its own: there it is made fit only with this (imports.h).
  char layer[PROP_VALUE_MAX]{};
  const bool late = __system_property_get("ro.dalvik.vm.native.bridge", layer) > 0 && *layer != '0';
  if (!late) older_rules();
  CHECK(vrapi_Initialize(&init) == 0);
  if (late) older_rules();
  CHECK(old_names());

  const auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  CHECK(eglInitialize(display, nullptr, nullptr));
  const EGLint wanted[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                        EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig config;
  EGLint count = 0;
  CHECK(eglChooseConfig(display, wanted, &config, 1, &count) && count);
  const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, tiny[]{EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  const auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  const auto surface = eglCreatePbufferSurface(display, config, tiny);
  CHECK(eglMakeCurrent(display, surface, surface, context));
  glGenFramebuffers(1, &g_framebuffer);

  const int width = vrapi_GetSystemPropertyInt(&java, 5), height = vrapi_GetSystemPropertyInt(&java, 6);
  LOG("headset %d, eye image %dx%d, view %.0fx%.0f degrees", vrapi_GetSystemPropertyInt(&java, 0), width, height,
      vrapi_GetSystemPropertyFloat(&java, 7), vrapi_GetSystemPropertyFloat(&java, 8));
  Chain* eyes = vrapi_CreateTextureSwapChain3(2, GL_SRGB8_ALPHA8, width, height, 1, 4);
  Chain* panel = vrapi_CreateTextureSwapChain3(0, GL_SRGB8_ALPHA8, 128, 64, 1, 1);
  Chain* curved = vrapi_CreateTextureSwapChain3(0, GL_SRGB8_ALPHA8, 64, 64, 1, 1);
  CHECK(eyes && panel && curved && vrapi_GetTextureSwapChainLength(eyes) == 4);
  CHECK(draw(vrapi_GetTextureSwapChainHandle(panel, 0), -1, 128, 64, {1, 0.3f, 0}, {{-1, 0, 1, 1, {1, 1, 1}}}));
  CHECK(draw(vrapi_GetTextureSwapChainHandle(curved, 0), -1, 64, 64, {0, 1, 1}, {{-1, 0, 1, 1, {1, 0, 1}}}));

  // Shown alone, when the tests ask for it: the same sky as demo.cpp's.
  char show[PROP_VALUE_MAX]{};
  Chain* sky = __system_property_get("debug.flatdemo.show", show) > 0 && !std::strcmp(show, "cube") ? vrapi_CreateTextureSwapChain3(3, GL_SRGB8_ALPHA8, 64, 64, 1, 1) : nullptr;
  constexpr Colour sides[]{{0, 1, 0}, {0, 0, 1}, {1, 1, 1}, {0.2f, 0.2f, 0.2f}, {1, 1, 0}, {1, 0, 0}};
  for (int side = 0; sky && side < 6; ++side)
    CHECK(draw(vrapi_GetTextureSwapChainHandle(sky, 0), kSide + side, 64, 64, sides[side], {{-1, -1, 1, 0, {1, 0.3f, 0}}, {-0.8f, -1, -0.5f, 1, {0, 1, 1}}}));

  Mobile* mobile = nullptr;
  float pressed[2]{};
  for (long long frame = 0; !g_stop;) {
    const bool front = g_front && g_window;
    if (front && !mobile) {
      const Mode mode{2, 0x10000, java, std::uint64_t(display), std::uint64_t(g_window.load()), std::uint64_t(context)};
      CHECK(mobile = vrapi_EnterVrMode(&mode));
      CHECK(vrapi_SetTrackingSpace(mobile, 3) == 0);  // from the floor
      Event event{};
      CHECK(vrapi_PollEvent(&event) == 0 && event.type == kVisible);
      while (vrapi_PollEvent(&event) == 0) {}
      LOG("state 5");
    } else if (!front && mobile) {
      vrapi_LeaveVrMode(mobile);
      mobile = nullptr;
      LOG("state 6");
    }
    if (!mobile) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      continue;
    }
    const double time = vrapi_GetPredictedDisplayTime(mobile, ++frame);
    const auto tracking = vrapi_GetPredictedTracking2(mobile, time);
    CHECK((tracking.status & 15) == 15);

    struct Marker { Vec at; float size; Colour colour; };
    std::vector<Marker> markers;
    for (int x = -4; x <= 4; ++x)
      for (int z = -6; z <= 4; ++z) markers.push_back({{float(x), 0, float(z)}, 0.03f, {0.2f, 0.2f, 0.2f}});
    markers.push_back({{0, 1.6f, -3}, 0.15f, {1, 0, 0}});
    markers.push_back({{3, 1.6f, 0}, 0.15f, {0, 1, 0}});
    markers.push_back({{-3, 1.6f, 0}, 0.15f, {0, 0, 1}});
    markers.push_back({{0, 1.6f, 3}, 0.15f, {1, 1, 0}});
    Device device{};
    int hands = 0;
    for (std::uint32_t i = 0; vrapi_EnumerateInputDevices(mobile, i, &device) == 0; ++i, ++hands) {
      Capabilities can{device};
      CHECK(device.type == kController && vrapi_GetInputDeviceCapabilities(mobile, &can.device) == 0 && (can.can & kTouchModel));
      const bool right = can.can & kRight;
      Controller held{{kController}};
      Tracking at{};
      CHECK(vrapi_GetCurrentInputState(mobile, device.id, &held.state) == 0 && vrapi_GetInputTrackingState(mobile, device.id, time, &at) == 0);
      const Vec hand = at.head.pose.position;
      markers.push_back({hand, 0.05f, right ? Colour{0, 1, 1} : Colour{1, 0, 1}});
      markers.push_back({hand + axis(at.head.pose, {0, 0, -0.5f}), 0.01f, {1, 1, 1}});
      if (held.trigger != pressed[right]) {
        LOG("%s trigger %.2f, buttons %08x, stick %.2f %.2f", right ? "right" : "left", held.trigger, held.buttons, held.stick.x, held.stick.y);
        vrapi_SetHapticVibrationSimple(mobile, device.id, held.trigger);
      }
      pressed[right] = held.trigger;
    }
    CHECK(hands == 2);

    Picture world{};
    world.layer = {kPicture, 0, {1, 1, 1, 1}, kOne, kZero, nullptr};
    world.head = tracking.head;
    const int index = int(frame % 4);
    for (int eye = 0; eye < 2; ++eye) {
      const auto &view = tracking.eye[eye].view, &project = tracking.eye[eye].projection;
      std::vector<Square> squares;
      for (const auto& m : markers) {
        const auto along = [&](int i) { return view.m[i][0] * m.at.x + view.m[i][1] * m.at.y + view.m[i][2] * m.at.z + view.m[i][3]; };
        const float x = along(0), y = along(1), ahead = -along(2);
        if (ahead < 0.1f) continue;
        const auto clip = [&](float v, int i) { return (project.m[i][i] * v - project.m[i][2] * ahead) / ahead; };
        squares.push_back({clip(x - m.size, 0), clip(y - m.size, 1), clip(x + m.size, 0), clip(y + m.size, 1), m.colour});
      }
      CHECK(draw(vrapi_GetTextureSwapChainHandle(eyes, index), eye, width, height, eye ? Colour{1, 0, 0} : Colour{0.02f, 0.03f, 0.06f}, squares));
      if (eye) g_first.look(vrapi_GetTextureSwapChainHandle(eyes, index));
      Matrix rays{};
      set_row(rays, 0, {0.5f * project.m[0][0], 0, 0.5f * project.m[0][2] - 0.5f});
      set_row(rays, 1, {0, 0.5f * project.m[1][1], 0.5f * project.m[1][2] - 0.5f});
      set_row(rays, 2, {0, 0, -1});
      set_row(rays, 3, {project.m[2][2], project.m[2][3], project.m[3][2]}, 1);
      world.eye[eye] = {eyes, index, rays, {0, 0, 1, 1}};
    }
    const auto& head = tracking.head.pose;
    const auto flat = [&](Vec centre, Vec up) {
      Picture out{world.layer, tracking.head, {}};
      out.layer.source = kAlpha, out.layer.destination = kOneMinusAlpha;
      out.eye[0] = out.eye[1] = {panel, 0, panel_rays(head, centre, {0.3f, 0, 0}, up), {0, 0, 1, 1}};
      return out;
    };
    const auto right = flat({0.9f, 2, -3}, {0, 0.15f, 0}), left = flat({-0.9f, 2, -3}, {0, -0.15f, 0});
    Curved bent{world.layer, tracking.head, {}};
    bent.layer.type = kCylinder;
    const float turn = 0.2f, times = kPi / turn;  // it covers so much of a circle, of which an image is half
    // Turned over as the port of Return to Castle Wolfenstein does: OpenGL's first row is the lowest, this layer's the top.
    Matrix place{{{times, 0, 0.5f - 0.5f * times, 0}, {0, -1, 1, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    bent.eye[0] = bent.eye[1] = {curved, 0, curve_rays(head, {0, 2.7f, 0}, 3, 0.4f), {0, 0, 1, 1}, place};
    Cube around{world.layer, tracking.head, {}, {0, 0, 0}, {{sky, 0}, {sky, 0}}};
    around.layer.type = kCube;
    const Vec x = axis(head, {1, 0, 0}), y = axis(head, {0, 1, 0}), z = axis(head, {0, 0, 1});
    set_row(around.rays, 0, {x.x, y.x, z.x}), set_row(around.rays, 1, {x.y, y.y, z.y}), set_row(around.rays, 2, {x.z, y.z, z.z}), around.rays.m[3][3] = 1;
    const Layer* const layers[]{sky ? &around.layer : &world.layer, &right.layer, &left.layer, &bent.layer};
    const Frame submit{0, 1, std::uint64_t(frame), time, 0, sky ? 1u : 4u, layers};
    CHECK(vrapi_SubmitFrame2(mobile, &submit) == 0);
    CHECK(eglGetCurrentContext() == context);  // the runtime gives it back
    if (frame == 10 || frame % 120 == 0) LOG("frame %lld, head at %.2f %.2f %.2f", frame, head.position.x, head.position.y, head.position.z);
  }
  return true;
}
}  // namespace

extern "C" JNIEXPORT void ANativeActivity_onCreate(ANativeActivity* activity, void*, size_t) {
  auto& c = *activity->callbacks;
  c.onResume = [](ANativeActivity*) { g_front = true; };
  c.onPause = [](ANativeActivity*) { g_front = false; };
  c.onNativeWindowCreated = [](ANativeActivity*, ANativeWindow* window) { g_window = window; };
  c.onNativeWindowDestroyed = [](ANativeActivity*, ANativeWindow*) { g_window = nullptr; };
  c.onDestroy = [](ANativeActivity*) { g_stop = true; };
  g_stop = false;
  std::thread([activity] {
    if (!play(activity)) LOG("game failed");
  }).detach();
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/compositor.h"

#include "phone/game_gles.h"

#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#include <android/native_window.h>
#include <android/surface_texture.h>
#include <android/surface_texture_jni.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <string>
#include <utility>

namespace flat::phone {
namespace {
constexpr std::int64_t kFormats[]{GL_SRGB8_ALPHA8, GL_RGBA8,  GL_RGBA16F,           GL_RGB10_A2,
                                  GL_R11F_G11F_B10F, GL_DEPTH24_STENCIL8, GL_DEPTH_COMPONENT24,
                                  GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT32F, GL_DEPTH32F_STENCIL8,
                                  // VrApi games may ask for these.
                                  GL_RGB565, GL_RGB5_A1, GL_RGBA4,
                                  GL_RG16F};  // for space warp, which is taken and not looked at

constexpr char kVertex[] = R"(#version 300 es
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texcoord;
out vec2 uv;
void main() { gl_Position = position; uv = texcoord; }
)";
// One program per texture type. Linear images are encoded for the screen; the
// ones without a colour space already hold what the screen shows.
constexpr char kFragment[] = R"(precision highp float;
uniform highp SAMPLER image;
MORE
uniform float layer;
uniform vec4 scale, bias;
uniform bool encode, opaque, premultiplied;
in vec2 uv;
out vec4 color;
void main() {
  vec4 c = FETCH;
  if (opaque) c.a = 1.0;
  c = c * scale + bias;
  vec3 s = clamp(c.rgb, 0.0, 1.0);
  if (encode) s = mix(s * 12.92, 1.055 * pow(s, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, s));
  float a = clamp(c.a, 0.0, 1.0);
  color = vec4(premultiplied ? s : s * a, a);
}
)";

enum Kind { kFlatImage, kArrayImage, kSurfaceImage, kCubeImage, kKinds };
constexpr const char* kHeads[kKinds]{
    "#define SAMPLER sampler2D\n#define MORE\n#define FETCH texture(image, uv)\n",
    "#define SAMPLER sampler2DArray\n#define MORE\n#define FETCH texture(image, vec3(uv, layer))\n",
    "#extension GL_OES_EGL_image_external_essl3 : require\n#define SAMPLER samplerExternalOES\n"
    // A headset takes its first row, the top, for OpenGL's first, the bottom: games turn it over.
    "#define MORE uniform mat4 turn;\n#define FETCH texture(image, (turn * vec4(uv.x, 1.0 - uv.y, 0.0, 1.0)).xy)\n",
    // A side of the cube at a time (layers.cpp), as OpenGL numbers and turns them.
    "#define SAMPLER samplerCube\n"
    "#define MORE vec3 towards(vec2 p, int side) { p = p * 2.0 - 1.0; "
    "return side == 0 ? vec3(1.0, -p.y, -p.x) : side == 1 ? vec3(-1.0, -p.y, p.x) : side == 2 ? vec3(p.x, 1.0, p.y) : "
    "side == 3 ? vec3(p.x, -1.0, -p.y) : side == 4 ? vec3(p.x, -p.y, 1.0) : vec3(-p.x, -p.y, -1.0); }\n"
    "#define FETCH texture(image, towards(uv, int(layer)))\n",
};
struct Program {
  GLuint name = 0;
  GLint layer = -1, scale = -1, bias = -1, encode = -1, opaque = -1, premultiplied = -1, turn = -1;
};

// Makes a context current for its scope, then gives the thread back its own.
class Scope {
 public:
  Scope(EGLDisplay display, EGLSurface surface, EGLContext context)
      : display_(display), old_display_(eglGetCurrentDisplay()), old_context_(eglGetCurrentContext()),
        old_draw_(eglGetCurrentSurface(EGL_DRAW)), old_read_(eglGetCurrentSurface(EGL_READ)) {
    ok_ = eglMakeCurrent(display, surface, surface, context) == EGL_TRUE;
    if (!ok_) PHONE_WARN("eglMakeCurrent failed: 0x%x", eglGetError());
  }
  ~Scope() {
    if (old_context_ != EGL_NO_CONTEXT) {
      if (eglMakeCurrent(old_display_, old_draw_, old_read_, old_context_)) return;
      // The game's window went away while it was not current.
      static std::atomic_bool told = false;
      if (!told.exchange(true)) PHONE_WARN("could not give the game its EGL surface back: 0x%x", eglGetError());
      if (eglMakeCurrent(old_display_, EGL_NO_SURFACE, EGL_NO_SURFACE, old_context_)) return;
    }
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;
  explicit operator bool() const { return ok_; }

 private:
  EGLDisplay display_, old_display_;
  EGLContext old_context_;
  EGLSurface old_draw_, old_read_;
  bool ok_ = false;
};

// The compositor's context, which shares the game's textures.
struct Context {
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLConfig config = nullptr;
  EGLContext context = EGL_NO_CONTEXT;
  EGLSurface idle = EGL_NO_SURFACE;  // when there is no window
  EGLContext game = EGL_NO_CONTEXT;  // the one that it shares with
  pid_t thread = 0;                  // the thread that had that one current then
  std::mutex mutex;                  // one thread at a time has it current
  ~Context() {
    if (idle != EGL_NO_SURFACE) eglDestroySurface(display, idle);
    if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
  }
};

std::shared_ptr<Context> share_with(EGLDisplay display, EGLConfig config, EGLContext game) {
  auto context = std::make_shared<Context>();
  context->display = display, context->config = config, context->game = game;
  if (eglGetCurrentContext() == game) context->thread = gettid();
  const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  context->context = eglCreateContext(display, config, game, version);
  if (context->context == EGL_NO_CONTEXT) {  // a game that turned error checks off shares only with one that did too
    const EGLint silent[]{EGL_CONTEXT_CLIENT_VERSION, 3, 0x31B3 /* EGL_CONTEXT_OPENGL_NO_ERROR_KHR */, EGL_TRUE, EGL_NONE};
    context->context = eglCreateContext(display, config, game, silent);
  }
  if (context->context == EGL_NO_CONTEXT) {
    PHONE_WARN("could not share the game's OpenGL ES context: 0x%x", eglGetError());
    return nullptr;
  }
  const EGLint size[]{EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
  context->idle = eglCreatePbufferSurface(display, config, size);
  return context;
}

class GlesImages final : public Images {
 public:
  GlesImages(std::shared_ptr<Context> context, const XrSwapchainCreateInfo& info, std::uint32_t count)
      : context_(std::move(context)), array_(info.arraySize > 1), cube_(info.faceCount == 6), encode_(linear(info.format)) {
    names_.resize(count ? count : info.createFlags & XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT ? 1 : 3);
    fences_.resize(names_.size());
  }
  GlesImages(std::shared_ptr<Context> context, GLuint theirs, bool cube)
      : context_(std::move(context)), names_{theirs}, fences_(1), array_(false), cube_(cube), encode_(false), theirs_(true) {}
  // A picture of our own.
  GlesImages(std::shared_ptr<Context> context, std::uint32_t width, std::uint32_t height, std::unique_ptr<Pixels> pixels)
      : context_(std::move(context)), names_(1), fences_(1), array_(false), cube_(false), encode_(false), pixels_(std::move(pixels)),
        width_(GLsizei(width)), height_(GLsizei(height)), points_(std::size_t(width) * height * 4) {}
  // An Android surface.
  GlesImages(std::shared_ptr<Context> context, std::uint32_t width, std::uint32_t height)
      : context_(std::move(context)), names_(1), fences_(1), array_(false), cube_(false), encode_(false) {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    auto* env = java_env();
    if (!scope || !env || env->ExceptionCheck()) return;
    glGenTextures(1, names_.data());
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, names_[0]);
    // The compositor has a sampler; some drivers still look at the texture's own, which wants smaller images.
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    const auto texture = env->FindClass("android/graphics/SurfaceTexture"), type = env->FindClass("android/view/Surface");
    const auto drawn = env->NewObject(texture, env->GetMethodID(texture, "<init>", "(I)V"), jint(names_[0]));
    if (!env->ExceptionCheck())
      env->CallVoidMethod(drawn, env->GetMethodID(texture, "setDefaultBufferSize", "(II)V"), jint(width), jint(height));
    const auto surface = env->ExceptionCheck() ? nullptr : env->NewObject(type, env->GetMethodID(type, "<init>", "(Landroid/graphics/SurfaceTexture;)V"), drawn);
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
      return;
    }
    drawn_ = env->NewGlobalRef(drawn);
    surface_ = env->NewGlobalRef(surface);
    source_ = ASurfaceTexture_fromSurfaceTexture(env, drawn);
    for (const auto local : {static_cast<jobject>(texture), static_cast<jobject>(type), drawn, surface}) env->DeleteLocalRef(local);
  }
  ~GlesImages() override {
    if (source_) ASurfaceTexture_release(source_);
    if (auto* env = surface_ ? java_env() : nullptr) {
      env->DeleteGlobalRef(surface_);
      env->DeleteGlobalRef(drawn_);
    }
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope) return;
    for (auto fence : fences_)
      if (fence) glDeleteSync(fence);
    if (!theirs_) glDeleteTextures(GLsizei(names_.size()), names_.data());
  }
  // Sampling gives light, not what a screen shows.
  static bool linear(std::int64_t format) {
    return format == GL_SRGB8_ALPHA8 || format == GL_RGBA16F || format == GL_R11F_G11F_B10F ||
           format == GL_COMPRESSED_SRGB8_ETC2 || format == GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2 ||
           format == GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC ||
           (format >= GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4 && format <= GL_COMPRESSED_SRGB8_ALPHA8_ASTC_12x12);
  }
  bool create(const XrSwapchainCreateInfo& info) {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope) return false;
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(GLsizei(names_.size()), names_.data());
    const auto type = target();
    for (auto name : names_) {
      glBindTexture(type, name);
      if (array_)
        glTexStorage3D(type, GLsizei(info.mipCount), GLenum(info.format), GLsizei(info.width), GLsizei(info.height),
                       GLsizei(info.arraySize));
      else
        glTexStorage2D(type, GLsizei(info.mipCount), GLenum(info.format), GLsizei(info.width), GLsizei(info.height));
      glTexParameteri(type, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(type, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(type, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(type, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(type, 0);
    const auto error = glGetError();
    glFinish();  // the game's context sees complete textures
    if (error != GL_NO_ERROR) PHONE_WARN("swapchain textures failed: 0x%x", error);
    return error == GL_NO_ERROR;
  }
  std::uint32_t count() const override { return std::uint32_t(names_.size()); }
  XrResult enumerate(std::uint32_t capacity, XrSwapchainImageBaseHeader* images) const override {
    auto* out = reinterpret_cast<XrSwapchainImageOpenGLESKHR*>(images);
    for (std::uint32_t i = 0; i < std::min(capacity, count()); ++i) {
      out[i].image = names_[i];
    }
    return XR_SUCCESS;
  }
  void released(std::uint32_t index) override {
    if (eglGetCurrentContext() == EGL_NO_CONTEXT) return;
    hear_game_gles();
    auto fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    std::lock_guard lock(fence_mutex_);
    std::swap(fences_[index], fence);
    if (fence) glDeleteSync(fence);
  }
  // On the compositor's context: the GPU waits for the game's rendering.
  void wait(std::uint32_t index) {
    if (source_) {
      ASurfaceTexture_updateTexImage(source_);
      ASurfaceTexture_getTransformMatrix(source_, turn_);
      return;
    }
    if (pixels_) {
      const bool first = !names_[0];
      if (pixels_->read(points_.data())) filled_ = true;
      else if (!first || !filled_) return;
      if (first) glGenTextures(1, names_.data());
      glBindTexture(GL_TEXTURE_2D, names_[0]);
      if (first) glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width_, height_);
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, points_.data());
      return;
    }
    std::lock_guard lock(fence_mutex_);
    if (theirs_) {
      GLint format = 0;
      glBindTexture(target(), names_[0]);
      glGetTexLevelParameteriv(cube_ ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
      encode_ = linear(format);
    }
    if (!fences_[index]) return;
    glWaitSync(fences_[index], 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(fences_[index]);
    fences_[index] = nullptr;
  }
  // Whether the context that is current here, the game's, has these textures. True without one, as nobody can tell.
  bool seen() const {
    return eglGetCurrentContext() == EGL_NO_CONTEXT || std::ranges::all_of(names_, [](GLuint name) { return glIsTexture(name) == GL_TRUE; });
  }
  // Whether they can be drawn with this context. A picture of our own comes along to a new one.
  bool belongs(const std::shared_ptr<Context>& context) {
    if (context_ == context) return true;
    if (!pixels_) return false;
    names_[0] = 0;
    context_ = context;
    return true;
  }
  GLenum target() const {
    return source_ ? GL_TEXTURE_EXTERNAL_OES : cube_ ? GL_TEXTURE_CUBE_MAP : array_ ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
  }
  Kind kind() const { return source_ ? kSurfaceImage : cube_ ? kCubeImage : array_ ? kArrayImage : kFlatImage; }
  // Nothing was drawn on it yet: a video's first picture may have no time of its own, but is upside down.
  bool empty() const { return source_ && time() == 0 && turn_[5] == 1; }
  std::int64_t time() const { return ASurfaceTexture_getTimestamp(source_); }
  const float* turn() const { return turn_; }
  jobject surface() const { return surface_; }
  GLuint name(std::uint32_t index) const { return names_[index]; }
  bool encode() const { return encode_; }

 private:
  std::shared_ptr<Context> context_;
  std::vector<GLuint> names_;
  std::vector<GLsync> fences_;
  std::mutex fence_mutex_;
  ASurfaceTexture* source_ = nullptr;
  jobject drawn_ = nullptr, surface_ = nullptr;
  float turn_[16]{};
  bool array_, cube_, encode_, theirs_ = false;
  std::unique_ptr<Pixels> pixels_;
  bool filled_ = false;
  GLsizei width_ = 0, height_ = 0;
  std::vector<std::byte> points_;
};

class GlesCompositor final : public Compositor {
 public:
  explicit GlesCompositor(std::shared_ptr<Context> context) : context_(std::move(context)) {}
  ~GlesCompositor() override {
    std::lock_guard lock(context_->mutex);
    clear();
    drop_window();
  }
  bool init() {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope) return false;
    if (!link(programs_[kFlatImage], kFlatImage) || !link(programs_[kArrayImage], kArrayImage)) return false;
    glGenVertexArrays(1, &vertices_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vertices_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glGenSamplers(1, &sampler_);
    glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    PHONE_LOG("OpenGL ES output: %s", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    return true;
  }
  std::span<const std::int64_t> formats() const override { return kFormats; }
  bool bottom_up() const override { return true; }
  XrResult create_images(const XrSwapchainCreateInfo& info, std::shared_ptr<Images>& out, std::uint32_t count) override {
    if (!count && std::ranges::find(kFormats, info.format) == std::end(kFormats)) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    const bool cube = info.faceCount == 6 && info.arraySize == 1 && info.width == info.height;
    if ((info.faceCount != 1 && !cube) || !info.sampleCount || (info.createFlags & XR_SWAPCHAIN_CREATE_PROTECTED_CONTENT_BIT))
      return XR_ERROR_FEATURE_UNSUPPORTED;
    // OpenGL ES smooths while it draws into a plain picture (GL_EXT_multisampled_render_to_texture). A game that asks for a smoothed one gets
    // that: Meta's plug-in goes on without looking whether it got any.
    if (info.sampleCount != 1) PHONE_LOG("a picture with %u samples a point is made with one", info.sampleCount);
    auto images = std::make_shared<GlesImages>(context_, info, count);
    if (!images->create(info)) return XR_ERROR_RUNTIME_FAILURE;
    if (!images->seen() && forsaken())
      if (auto moved = follow(info, count)) images = std::move(moved);
    out = std::move(images);
    return XR_SUCCESS;
  }

  std::shared_ptr<Images> adopt(std::uint32_t texture, bool cube) override { return std::make_shared<GlesImages>(context_, texture, cube); }

  jobject create_surface(std::uint32_t width, std::uint32_t height, std::shared_ptr<Images>& out) override {
    auto images = std::make_shared<GlesImages>(context_, width, height);
    out = images;
    return images->surface();
  }

  std::shared_ptr<Images> create_picture(std::uint32_t width, std::uint32_t height, std::unique_ptr<Pixels> pixels) override {
    return std::make_shared<GlesImages>(context_, width, height, std::move(pixels));
  }

  void present(std::span<const Draw> draws) override {
    std::lock_guard staying(moving_);
    std::lock_guard lock(context_->mutex);
    const auto now = screen().current();
    if (now.generation != generation_) {
      drop_window();
      generation_ = now.generation;
      if (now.window) {
        surface_ = eglCreateWindowSurface(context_->display, context_->config, now.window, nullptr);
        if (surface_ == EGL_NO_SURFACE) PHONE_WARN("eglCreateWindowSurface failed: 0x%x", eglGetError());
        else PHONE_LOG("Showing the game on the screen");
        fresh_ = true;
      }
    }
    if (now.window) ANativeWindow_release(now.window);
    if (surface_ == EGL_NO_SURFACE) return;
    Scope scope(context_->display, surface_, context_->context);
    if (!scope) return drop_window();
    // Frames are paced by xrWaitFrame. The game's thread must not wait here too.
    if (std::exchange(fresh_, false)) eglSwapInterval(context_->display, 0);
    EGLint width = 0, height = 0;
    eglQuerySurface(context_->display, surface_, EGL_WIDTH, &width);
    eglQuerySurface(context_->display, surface_, EGL_HEIGHT, &height);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glBindVertexArray(vertices_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, sampler_);
    for (const auto& draw : draws) {
      auto& images = static_cast<GlesImages&>(*draw.images);
      if (!images.belongs(context_)) continue;
      images.wait(draw.index);
      auto& program = programs_[images.kind()];
      if (images.empty() || (!program.name && !link(program, images.kind()))) continue;
      glUseProgram(program.name);
      if (program.turn >= 0) glUniformMatrix4fv(program.turn, 1, GL_FALSE, images.turn());
      // An emulator's OpenGL ES may take a surface of Android's for a flat texture, and what is bound as one for it.
      if (images.kind() == kSurfaceImage) glBindTexture(GL_TEXTURE_2D, 0);
      glBindTexture(images.target(), images.name(draw.index));
      glUniform1f(program.layer, float(draw.layer));
      glUniform4fv(program.scale, 1, &draw.scale.r);
      glUniform4fv(program.bias, 1, &draw.bias.r);
      glUniform1i(program.encode, images.encode());
      glUniform1i(program.opaque, !draw.blend);
      glUniform1i(program.premultiplied, draw.premultiplied);
      constexpr GLenum shares[]{GL_ZERO, GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA};
      if (draw.blend) glEnable(GL_BLEND);
      else glDisable(GL_BLEND);
      glBlendFunc(shares[int(draw.picture)], shares[int(draw.below)]);
      glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(draw.triangles.size() * sizeof(Vertex)), draw.triangles.data(),
                   GL_STREAM_DRAW);
      glDrawArrays(GL_TRIANGLES, 0, GLsizei(draw.triangles.size()));
    }
    const auto error = glGetError();
    if (error != GL_NO_ERROR && !std::exchange(warned_, true)) PHONE_WARN("drawing the frame failed: 0x%x", error);
    if (!eglSwapBuffers(context_->display, surface_)) {
      PHONE_WARN("eglSwapBuffers failed: 0x%x", eglGetError());
      lost_ = true;
    } else {
      screen().pictures.fetch_add(1, std::memory_order_relaxed);
    }
    if (std::exchange(lost_, false)) {
      eglMakeCurrent(context_->display, context_->idle, context_->idle, context_->context);
      drop_window();
    }
  }

  static bool link(Program& out, Kind kind) {
    const std::string head = std::string("#version 300 es\n") + kHeads[kind];
    const auto compile = [](GLenum type, const std::string& text) {
      const auto shader = glCreateShader(type);
      const char* source = text.c_str();
      glShaderSource(shader, 1, &source, nullptr);
      glCompileShader(shader);
      GLint ok = 0;
      glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
      if (!ok) {
        char log[512]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        PHONE_WARN("shader: %s", log);
      }
      return shader;
    };
    const auto vertex = compile(GL_VERTEX_SHADER, kVertex);
    const auto fragment = compile(GL_FRAGMENT_SHADER, head + kFragment);
    out.name = glCreateProgram();
    glAttachShader(out.name, vertex);
    glAttachShader(out.name, fragment);
    glLinkProgram(out.name);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint ok = 0;
    glGetProgramiv(out.name, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    out.layer = glGetUniformLocation(out.name, "layer");
    out.scale = glGetUniformLocation(out.name, "scale");
    out.bias = glGetUniformLocation(out.name, "bias");
    out.encode = glGetUniformLocation(out.name, "encode");
    out.opaque = glGetUniformLocation(out.name, "opaque");
    out.premultiplied = glGetUniformLocation(out.name, "premultiplied");
    out.turn = glGetUniformLocation(out.name, "turn");
    return true;
  }

 private:
  // With the context's mutex held.
  void clear() {
    Scope scope(context_->display, context_->idle, context_->context);
    if (scope) {
      for (auto& program : programs_) glDeleteProgram(program.name);
      glDeleteBuffers(1, &buffer_);
      glDeleteVertexArrays(1, &vertices_);
      glDeleteSamplers(1, &sampler_);
    }
    programs_ = {};
    vertices_ = buffer_ = sampler_ = 0;
  }
  // Whether the game has given up the context that ours shares with. A new one may have got the old one's address, and SDL's games leave the
  // old one lying about: then the thread that had it has another. A second thread with a context of its own says nothing.
  bool forsaken() const {
    if (eglGetCurrentDisplay() != context_->display) return false;
    if (eglGetCurrentContext() == context_->game || gettid() == context_->thread) return true;
    EGLint version = 0;
    const bool lives = eglQueryContext(context_->display, context_->game, EGL_CONTEXT_CLIENT_VERSION, &version);
    if (!lives) eglGetError();  // it is not the game's
    return !lives;
  }
  // Quake 3's ports begin their graphics anew when they know the size of a headset's pictures, with VR already running: what is made
  // for the old context is not there for the new one. Null, and nothing has changed, when that does not help.
  std::shared_ptr<GlesImages> follow(const XrSwapchainCreateInfo& info, std::uint32_t count) {
    auto context = share_with(context_->display, context_->config, eglGetCurrentContext());
    if (!context) return nullptr;
    auto images = std::make_shared<GlesImages>(context, info, count);
    if (!images->create(info) || !images->seen()) return nullptr;
    std::lock_guard moving(moving_);
    {
      const auto old = context_;
      std::lock_guard lock(old->mutex);
      clear();
    }
    context_ = std::move(context);
    warned_ = false;
    PHONE_LOG("the game began its graphics anew: so does the screen");
    if (!init()) PHONE_WARN("nothing can be drawn on the screen any more");
    return images;
  }
  void drop_window() {
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(context_->display, surface_);
    surface_ = EGL_NO_SURFACE;
  }

  std::shared_ptr<Context> context_;
  std::mutex moving_;  // to another context, not while a frame is drawn; taken before the context's own
  std::array<Program, kKinds> programs_;
  GLuint vertices_ = 0, buffer_ = 0, sampler_ = 0;
  EGLSurface surface_ = EGL_NO_SURFACE;
  std::uint64_t generation_ = 0;
  bool fresh_ = false, warned_ = false, lost_ = false;
};

class GlesPixels final : public SurfacePixels {
 public:
  GlesPixels(std::shared_ptr<Context> context, std::uint32_t width, std::uint32_t height)
      : context_(std::move(context)), images_(context_, width, height), width_(GLsizei(width)), height_(GLsizei(height)) {}
  ~GlesPixels() override {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope) return;
    glDeleteProgram(program_.name);
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vertices_);
    glDeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &target_);
  }
  bool init() {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope || !images_.surface() || !GlesCompositor::link(program_, kSurfaceImage)) return false;
    // The picture's first row goes to the framebuffer's.
    const Vertex corners[]{{-1, -1, 0, 1, 0, 0}, {1, -1, 0, 1, 1, 0}, {-1, 1, 0, 1, 0, 1}, {1, 1, 0, 1, 1, 1}};
    glGenVertexArrays(1, &vertices_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vertices_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glGenTextures(1, &target_);
    glBindTexture(GL_TEXTURE_2D, target_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width_, height_);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target_, 0);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR;
  }
  jobject surface() const override { return images_.surface(); }
  bool read(void* rgba) override {
    std::lock_guard lock(context_->mutex);
    Scope scope(context_->display, context_->idle, context_->context);
    if (!scope) return false;
    images_.wait(0);
    if (images_.empty()) return false;
    const auto time = images_.time();
    if (time != 0 && time == std::exchange(seen_, time)) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width_, height_);
    glUseProgram(program_.name);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, images_.name(0));
    glUniformMatrix4fv(program_.turn, 1, GL_FALSE, images_.turn());
    glUniform4f(program_.scale, 1, 1, 1, 1);
    glUniform4f(program_.bias, 0, 0, 0, 0);
    glUniform1i(program_.encode, 0);
    glUniform1i(program_.opaque, 0);
    glUniform1i(program_.premultiplied, 1);
    glBindVertexArray(vertices_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return glGetError() == GL_NO_ERROR;
  }

 private:
  std::shared_ptr<Context> context_;
  GlesImages images_;
  GLsizei width_, height_;
  Program program_;
  GLuint vertices_ = 0, buffer_ = 0, target_ = 0, framebuffer_ = 0;
  std::int64_t seen_ = 0;
};

// An OpenGL ES context of our own, for all such surfaces of a game that has none.
std::shared_ptr<Context> own_context() {
  static std::mutex mutex;
  static std::weak_ptr<Context> made;
  std::lock_guard lock(mutex);
  if (auto before = made.lock()) return before;
  auto context = std::make_shared<Context>();
  context->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  const EGLint wanted[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  const EGLint version[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, size[]{EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
  EGLint count = 0;
  if (!eglInitialize(context->display, nullptr, nullptr) || !eglChooseConfig(context->display, wanted, &context->config, 1, &count) || !count)
    return nullptr;
  context->context = eglCreateContext(context->display, context->config, EGL_NO_CONTEXT, version);
  if (context->context == EGL_NO_CONTEXT) return nullptr;
  context->idle = eglCreatePbufferSurface(context->display, context->config, size);
  made = context;
  return context;
}
}  // namespace

std::unique_ptr<SurfacePixels> make_surface_pixels(std::uint32_t width, std::uint32_t height) {
  auto context = own_context();
  if (!context) return nullptr;
  auto out = std::make_unique<GlesPixels>(std::move(context), width, height);
  if (!out->init()) return nullptr;
  return out;
}

std::span<const std::int64_t> gles_formats() { return kFormats; }
std::unique_ptr<Compositor> make_gles_compositor(const XrGraphicsBindingOpenGLESAndroidKHR& binding) {
  EGLConfig config = nullptr;
  const EGLint wanted[]{EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  std::array<EGLConfig, 64> configs{};
  EGLint count = 0;
  eglChooseConfig(binding.display, wanted, configs.data(), EGLint(configs.size()), &count);
  // eglChooseConfig puts the deepest colours first: take plain 8-bit ones without depth where there are any.
  for (int plain = 1; plain >= 0 && !config; --plain)
    for (EGLint i = 0; i < count && !config; ++i) {
      EGLint red = 0, depth = 0, samples = 0;
      eglGetConfigAttrib(binding.display, configs[i], EGL_RED_SIZE, &red);
      eglGetConfigAttrib(binding.display, configs[i], EGL_DEPTH_SIZE, &depth);
      eglGetConfigAttrib(binding.display, configs[i], EGL_SAMPLES, &samples);
      if (red == 8 && samples == 0 && (!plain || depth == 0)) config = configs[i];
    }
  if (!config) {
    PHONE_WARN("no EGL configuration can draw on the screen");
    return nullptr;
  }
  auto context = share_with(binding.display, config, binding.context);
  if (!context) return nullptr;
  auto out = std::make_unique<GlesCompositor>(std::move(context));
  if (!out->init()) return nullptr;
  return out;
}

void Screen::set(ANativeWindow* window) {
  std::lock_guard lock(mutex_);
  if (window_) ANativeWindow_release(window_);
  window_ = window;
  ++generation_;
}
Screen::Current Screen::current() const {
  std::lock_guard lock(mutex_);
  if (window_) ANativeWindow_acquire(window_);
  return {window_, generation_};
}
Screen& screen() {
  [[clang::no_destroy]] static Screen value;
  return value;
}
}  // namespace flat::phone

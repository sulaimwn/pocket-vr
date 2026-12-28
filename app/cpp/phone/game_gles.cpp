// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/game_gles.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>  // after the one above
#include <dlfcn.h>
#include <sys/system_properties.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "phone/game_vulkan.h"
#include "phone/imports.h"
#include "phone/runtime.h"

namespace flat::phone {
#if defined(__LP64__) && FLAT_LAB  // 32-bit ARM's import tables have another shape
namespace {
EGLint attribute(EGLDisplay display, EGLConfig config, EGLint name) {
  EGLint value = 0;
  eglGetConfigAttrib(display, config, name, &value);
  return value;
}
// The entry to pass off as plain; null when the device has a plain one.
EGLConfig find_stand_in(EGLDisplay display) {
  static std::array<EGLConfig, 1024> configs;
  EGLint count = 0;
  if (!eglGetConfigs(display, configs.data(), EGLint(configs.size()), &count)) return nullptr;
  constexpr EGLint surfaces = EGL_WINDOW_BIT | EGL_PBUFFER_BIT;
  EGLConfig best = nullptr;
  EGLint extra = 0;
  for (EGLint i = 0; i < count; ++i) {
    const auto config = configs[std::size_t(i)];
    if (attribute(display, config, EGL_RED_SIZE) != 8 || attribute(display, config, EGL_GREEN_SIZE) != 8 ||
        attribute(display, config, EGL_BLUE_SIZE) != 8 || attribute(display, config, EGL_ALPHA_SIZE) != 8 ||
        attribute(display, config, EGL_SAMPLES) != 0 ||
        !(attribute(display, config, EGL_RENDERABLE_TYPE) & EGL_OPENGL_ES3_BIT_KHR) ||
        (attribute(display, config, EGL_SURFACE_TYPE) & surfaces) != surfaces)
      continue;
    const auto bits = attribute(display, config, EGL_DEPTH_SIZE) + attribute(display, config, EGL_STENCIL_SIZE);
    if (!bits) return nullptr;
    if (!best || bits < extra) best = config, extra = bits;
  }
  if (best) PHONE_LOG("EGL has no configuration without depth among %d: offering one with %d bits of it", count, extra);
  else PHONE_WARN("EGL has no usable configuration among %d", count);
  return best;
}
EGLBoolean get_config_attrib(EGLDisplay display, EGLConfig config, EGLint name, EGLint* value) {
  const auto ok = eglGetConfigAttrib(display, config, name, value);
  if (!ok || !value || !*value || (name != EGL_DEPTH_SIZE && name != EGL_STENCIL_SIZE)) return ok;
  static std::once_flag once;
  static EGLConfig stand_in = nullptr;
  std::call_once(once, [&] { stand_in = find_stand_in(display); });
  if (stand_in && config == stand_in) *value = 0;
  return ok;
}

// GL_EXT_multisampled_render_to_texture for a driver without it.
void GL_APIENTRY plain_storage(GLenum target, GLsizei, GLenum format, GLsizei width, GLsizei height) {
  glRenderbufferStorage(target, format, width, height);
}
void GL_APIENTRY plain_texture(GLenum target, GLenum attachment, GLenum kind, GLuint texture, GLint level, GLsizei) {
  glFramebufferTexture2D(target, attachment, kind, texture, level);
}
bool renders_multisampled() {
  GLint count = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  for (GLint i = 0; i < count; ++i) {
    const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
    if (name && !std::strcmp(name, "GL_EXT_multisampled_render_to_texture")) return true;
  }
  return false;
}
using Function = decltype(eglGetProcAddress(nullptr));

// GL_OVR_multiview_multisampled_render_to_texture for a driver that has GL_OVR_multiview alone.
constexpr const char *kSmoothViews = "GL_OVR_multiview_multisampled_render_to_texture", *kTimer = "GL_EXT_disjoint_timer_query";
constexpr const char* kSmooth = "GL_EXT_multisampled_render_to_texture";

// setprop debug.flatplay.gl 1: what the driver has against the game's calls, each thing once.
void GL_APIENTRY complaint(GLenum, GLenum type, GLuint, GLenum, GLsizei, const GLchar* words, const void*) {
  static std::mutex mutex;
  static std::set<std::string> told;
  std::lock_guard lock(mutex);
  if (type == GL_DEBUG_TYPE_ERROR_KHR && words && told.size() < 60 && told.insert(words).second) PHONE_WARN("OpenGL ES: %s", words);
}
void listen_to_driver() {  // in each context
  static const bool wanted = [] {
    char on[PROP_VALUE_MAX]{};
    return __system_property_get("debug.flatplay.gl", on) > 0 && *on == '1';
  }();
  if (!wanted) return;
  static std::mutex mutex;
  static std::set<EGLContext> heard;
  std::lock_guard lock(mutex);
  const auto listen = PFNGLDEBUGMESSAGECALLBACKKHRPROC(eglGetProcAddress("glDebugMessageCallbackKHR"));
  if (!listen || !heard.insert(eglGetCurrentContext()).second) return;
  listen(complaint, nullptr);
  glEnable(GL_DEBUG_OUTPUT_KHR);
  PHONE_LOG("listening to the graphics driver");
}

struct Offer {
  std::vector<std::string> names;  // empty when the driver can do it all
  std::string all;
  bool plain_views = false;  // it draws both eyes at once only without smoothing
};
const Offer& offer() {  // for a thread with a context
  static const Offer made = [] {
    Offer o;
    bool views = false, smooth = false, packs = false;
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
      const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
      if (!name) continue;
      views |= !std::strcmp(name, "GL_OVR_multiview"), smooth |= !std::strcmp(name, kSmoothViews);
      // Pictures packed for a PC's graphics. Where a driver takes them, engines look for those of the game's (Godot), which brings what a headset takes.
      const std::string_view one = name;
      if (one.find("_s3tc") != one.npos || one.find("_dxt") != one.npos || one.find("_rgtc") != one.npos || one.find("_bptc") != one.npos) packs = true;
      else o.names.emplace_back(name);
    }
    if (packs) PHONE_LOG("OpenGL ES takes a PC's packed pictures: the game is not told");
    if (views && !smooth) {
      PHONE_LOG("OpenGL ES draws both eyes at once only without smoothing: so does the game");
      o.plain_views = true;
      o.names.emplace_back(kSmoothViews);
      // It builds on this one. Unity 6 trips over the one without the other, and draws nothing.
      if (!std::ranges::contains(o.names, kSmooth)) o.names.emplace_back(kSmooth);
      // Whoever measures time while drawing both eyes at once has every draw refused by such a driver.
      std::erase(o.names, kTimer);
    } else if (!packs) return Offer{};
    // Part of every newer version, so that only Qualcomm's driver still lists it: there, games look for it (Quake 3's port).
    if (constexpr const char* kTargets = "GL_OES_framebuffer_object"; !std::ranges::contains(o.names, kTargets)) o.names.emplace_back(kTargets);
    for (const auto& name : o.names) o.all.append(name).append(" ");
    return o;
  }();
  return made;
}
bool stands_in() {
  if (eglGetCurrentContext() == EGL_NO_CONTEXT || offer().names.empty()) return false;
  listen_to_driver();
  return true;
}
const GLubyte* GL_APIENTRY get_string(GLenum name) {
  return name == GL_EXTENSIONS && stands_in() ? reinterpret_cast<const GLubyte*>(offer().all.c_str()) : glGetString(name);
}
const GLubyte* GL_APIENTRY get_string_i(GLenum name, GLuint index) {
  if (name != GL_EXTENSIONS || !stands_in() || index >= offer().names.size()) return glGetStringi(name, index);
  return reinterpret_cast<const GLubyte*>(offer().names[index].c_str());
}
void GL_APIENTRY get_integer(GLenum name, GLint* value) {
  if (name == GL_NUM_EXTENSIONS && value && stands_in()) *value = GLint(offer().names.size());
  else glGetIntegerv(name, value);
}
void GL_APIENTRY smooth_views(GLenum target, GLenum attachment, GLuint texture, GLint level, GLsizei samples, GLint first, GLsizei count) {
  static const auto smooth = PFNGLFRAMEBUFFERTEXTUREMULTISAMPLEMULTIVIEWOVRPROC(eglGetProcAddress("glFramebufferTextureMultisampleMultiviewOVR"));
  static const auto plain = PFNGLFRAMEBUFFERTEXTUREMULTIVIEWOVRPROC(eglGetProcAddress("glFramebufferTextureMultiviewOVR"));
  if (stands_in() && offer().plain_views && plain) plain(target, attachment, texture, level, first, count);
  else if (smooth) smooth(target, attachment, texture, level, samples, first, count);
}
// The same for one eye, by names looked up in the library. Whether the driver can is asked when they are called.
void GL_APIENTRY smooth_storage(GLenum target, GLsizei samples, GLenum format, GLsizei width, GLsizei height) {
  static const auto smooth = PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC(eglGetProcAddress("glRenderbufferStorageMultisampleEXT"));
  static const bool can = smooth && renders_multisampled();
  can ? smooth(target, samples, format, width, height) : plain_storage(target, samples, format, width, height);
}
void GL_APIENTRY smooth_texture(GLenum target, GLenum attachment, GLenum kind, GLuint texture, GLint level, GLsizei samples) {
  static const auto smooth = PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC(eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"));
  static const bool can = smooth && renders_multisampled();
  can ? smooth(target, attachment, kind, texture, level, samples) : plain_texture(target, attachment, kind, texture, level, samples);
}
// Qualcomm's compiler, which a headset has, lets pass what others refuse by the letter of the language: whole numbers
// handed from corner to point without "flat" (Unreal's), a pixel's shader that never says how fine its numbers are, and
// several results of it without a place each (Oculus' old framework, which adds one that is never used). And an empty line
// before the one with the version, as a text in C++ written over several lines has it.
struct Declared {
  std::size_t at = std::string::npos;  // where "in" or "out" stands in the line
  bool placed = false;                 // after a layout
  std::string_view type, name;
};
// [layout(...)] out [highp] uint name;
Declared declared(std::string_view line, std::string_view mark) {
  const auto after = [&](std::size_t from) { return from == line.npos ? from : line.find_first_not_of(" \t", from); };
  const auto word = [&](std::size_t from) { return from == line.npos ? std::string_view() : line.substr(from, line.find_first_of(" \t(;[", from) - from); };
  Declared out;
  auto p = after(0);
  if (word(p) == "layout") out.placed = true, p = after(std::min(line.find(')', p), line.size() - 1) + 1);
  if (word(p) != mark) return out;
  auto type = after(p + mark.size());
  if (const auto fine = word(type); fine == "highp" || fine == "mediump" || fine == "lowp") type = after(type + fine.size());
  out.type = word(type);
  const auto name = after(type == line.npos ? type : type + out.type.size());
  out.name = word(name);
  // A whole statement: "in int a," may stand in a function's list, too.
  if (const auto end = name == line.npos ? name : line.find_first_of(";()", name); !out.name.empty() && end != line.npos && line[end] == ';') out.at = p;
  return out;
}
bool mentions(std::string_view line, std::string_view name) {
  const auto part_of_a_word = [&](std::size_t i) { return i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_'); };
  for (auto at = line.find(name); at != line.npos; at = line.find(name, at + 1))
    if (!(at && part_of_a_word(at - 1)) && !part_of_a_word(at + name.size())) return true;
  return false;
}
std::string by_the_letter(std::string_view source, bool vertex) {
  if (const auto first = source.find_first_not_of(" \t\r\n"); first != source.npos && source.substr(first).starts_with("#version")) source.remove_prefix(first);
  std::vector<std::string> lines;
  bool newer = false;  // than the first language, which knows of none of this but how fine numbers are
  for (std::size_t at = 0; at < source.size();) {
    const auto end = std::min(source.find('\n', at), source.size() - 1) + 1;
    lines.emplace_back(source.substr(at, end - at));
    at = end;
  }
  for (auto& line : lines)
    if (const auto one = declared(line, vertex ? "out" : "in"); one.at != line.npos && (one.type == "int" || one.type == "uint" || one.type.starts_with("ivec") || one.type.starts_with("uvec")))
      line.insert(one.at, "flat ");
  const auto order = [&](std::string_view line) {  // to the compiler itself: "version", "if" and the like
    const auto first = line.find_first_not_of(" \t");
    if (first == line.npos || line[first] != '#') return std::string_view();
    return line.substr(std::min(line.find_first_not_of(" \t", first + 1), line.size()));
  };
  // Where the first statement may stand: after what has to come before, and outside any condition.
  std::size_t begin = 0;
  int depth = 0;
  bool late = false;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    const auto what = order(lines[i]);
    if (what.starts_with("if")) ++depth;
    if (what.starts_with("version")) newer |= what.find("300") != what.npos || what.find("310") != what.npos || what.find("320") != what.npos;
    if (what.starts_with("version") || what.starts_with("extension")) late = depth > 0, begin = i + 1;
    if (what.starts_with("endif") && --depth == 0 && std::exchange(late, false)) begin = i + 1;
  }
  // How fine the numbers of these kinds are has to be said where they are used.
  std::string fine;
  for (const char* kind : {"float", "sampler3D", "sampler2DShadow", "samplerCubeShadow", "sampler2DArray", "sampler2DArrayShadow", "isampler2D", "isampler3D",
                           "isamplerCube", "isampler2DArray", "usampler2D", "usampler3D", "usamplerCube", "usampler2DArray", "sampler2DMS"}) {
    const bool number = !std::strcmp(kind, "float");
    if (number ? vertex : !newer) continue;
    bool used = number, said = false;
    for (const auto& line : lines) used |= mentions(line, kind), said |= mentions(line, "precision") && mentions(line, kind);
    if (used && !said) fine += std::string("precision highp ") + kind + ";\n";
  }
  if (!vertex) {
    struct Result { std::size_t line, at; bool used; };
    std::vector<Result> results;
    bool placed = false;
    for (std::size_t i = 0; i < lines.size(); ++i)
      if (const auto one = declared(lines[i], "out"); one.at != lines[i].npos) {
        placed |= one.placed;
        bool used = false;
        for (std::size_t j = 0; j < lines.size(); ++j) used |= j != i && order(lines[j]).empty() && mentions(lines[j], one.name);
        results.push_back({i, one.at, used});
      }
    if (results.size() > 1 && !placed) {
      std::ranges::stable_partition(results, &Result::used);
      for (std::size_t i = 0; i < results.size(); ++i) lines[results[i].line].insert(results[i].at, "layout(location = " + std::to_string(i) + ") ");
    }
  }
  if (!fine.empty()) lines.insert(lines.begin() + std::ptrdiff_t(begin), fine);
  std::string out;
  for (const auto& line : lines) out += line;
  return out;
}
bool compiles(GLuint shader, const std::string& text) {
  const GLchar* all = text.c_str();
  GLint good = GL_FALSE;
  glShaderSource(shader, 1, &all, nullptr);
  glCompileShader(shader);
  glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
  return good;
}
bool goes_by_the_letter() {  // for a thread with a context
  static const bool strict = [] {
    bool all = true;
    for (const char* text : {"#version 300 es\nout vec4 c;\nvoid main() { c = vec4(1.0); }\n",
                             "\n#version 300 es\nprecision highp float;\nout vec4 c;\nvoid main() { c = vec4(1.0); }\n",
                             "#version 300 es\nprecision highp float;\nin highp uint n;\nout vec4 c;\nvoid main() { c = vec4(float(n)); }\n",
                             "#version 300 es\nprecision highp float;\nout vec4 c;\nout vec4 d;\nvoid main() { c = vec4(1.0); }\n"}) {
      const auto shader = glCreateShader(GL_FRAGMENT_SHADER);
      all &= shader && compiles(shader, text);
      glDeleteShader(shader);
    }
    if (!all) PHONE_LOG("OpenGL ES takes shaders by the letter: those it refuses are told more exactly");
    return !all;
  }();
  return strict;
}
// Only what the driver has refused is changed.
void GL_APIENTRY compile_shader(GLuint shader) {
  glCompileShader(shader);
  GLint good = GL_TRUE, type = 0, size = 0;
  if (eglGetCurrentContext() == EGL_NO_CONTEXT || !goes_by_the_letter()) return;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
  if (good) return;
  glGetShaderiv(shader, GL_SHADER_TYPE, &type);
  glGetShaderiv(shader, GL_SHADER_SOURCE_LENGTH, &size);
  if ((type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER) || size <= 1) return;
  std::string own(std::size_t(size), 0);
  GLsizei length = 0;
  glGetShaderSource(shader, size, &length, own.data());
  own.resize(std::size_t(length));
  // Still refused: the game reads what is wrong with its own.
  if (const auto exact = by_the_letter(own, type == GL_VERTEX_SHADER); exact != own && !compiles(shader, exact)) compiles(shader, own);
}
// Engines ask for functions by their names, in one of two ways: Unity for each, others only for the newer ones. These decide only when they are called.
Function chosen(const char* name) {
  if (!name || std::strncmp(name, "gl", 2)) return nullptr;
  if (!std::strcmp(name, "glGetString")) return Function(get_string);
  if (!std::strcmp(name, "glGetStringi")) return Function(get_string_i);
  if (!std::strcmp(name, "glGetIntegerv")) return Function(get_integer);
  if (!std::strcmp(name, "glFramebufferTextureMultisampleMultiviewOVR")) return Function(smooth_views);
  if (!std::strcmp(name, "glCompileShader")) return Function(compile_shader);
  return nullptr;
}
// Drivers give an address for functions they do not have, as EGL allows.
Function get_proc_address(const char* name) {
  if (const auto ours = chosen(name)) return ours;
  Function plain = nullptr;
  if (name && !std::strcmp(name, "glRenderbufferStorageMultisampleEXT")) plain = Function(plain_storage);
  if (name && !std::strcmp(name, "glFramebufferTexture2DMultisampleEXT")) plain = Function(plain_texture);
  if (!plain || eglGetCurrentContext() == EGL_NO_CONTEXT || renders_multisampled()) return eglGetProcAddress(name);
  static std::once_flag once;
  std::call_once(once, [] { PHONE_LOG("OpenGL ES cannot multisample into textures: the game draws without it"); });
  return plain;
}
void* engine_symbol(void* library, const char* name) {
  const auto ours = !name                                                          ? nullptr
                    : !std::strcmp(name, "eglGetProcAddress")                    ? Function(get_proc_address)
                    : !std::strcmp(name, "glRenderbufferStorageMultisampleEXT")  ? Function(smooth_storage)
                    : !std::strcmp(name, "glFramebufferTexture2DMultisampleEXT") ? Function(smooth_texture)
                                                                                 : chosen(name);
  if (ours) return reinterpret_cast<void*>(ours);
  if (void* const tried = chosen_vulkan(name)) return tried;
  [[clang::musttail]] return dlsym(library, name);  // which looks at who calls it, for the next of a name after them
}

// Only on an emulator that runs ARM programs through a layer: that has no such function, and stops at it.
jint created_vms(JavaVM** out, jsize room, jsize* count) {
  auto* env = java_env();
  JavaVM* vm = nullptr;
  if (!env || env->GetJavaVM(&vm) != JNI_OK) return JNI_ERR;
  if (out && room > 0) *out = vm;
  if (count) *count = 1;
  return JNI_OK;
}
void* sound_symbol(void* library, const char* name) {
  return name && !std::strcmp(name, "JNI_GetCreatedJavaVMs") ? reinterpret_cast<void*>(created_vms) : dlsym(library, name);
}

}  // namespace

void adapt_graphics(const GameLibrary& library) {
  library.replace("eglGetProcAddress", reinterpret_cast<void*>(&eglGetProcAddress), reinterpret_cast<void*>(&get_proc_address));
  library.replace("glGetString", reinterpret_cast<void*>(&glGetString), reinterpret_cast<void*>(&get_string));
  library.replace("glGetStringi", reinterpret_cast<void*>(&glGetStringi), reinterpret_cast<void*>(&get_string_i));
  library.replace("glGetIntegerv", reinterpret_cast<void*>(&glGetIntegerv), reinterpret_cast<void*>(&get_integer));
  library.replace("glCompileShader", reinterpret_cast<void*>(&glCompileShader), reinterpret_cast<void*>(&compile_shader));
  if (library.name == "libunity.so" || library.name.starts_with("libSDL")) library.replace("dlsym", reinterpret_cast<void*>(&dlsym), reinterpret_cast<void*>(&engine_symbol));
  if (library.name == "libMetaXRAudioUnity.so" && through_a_layer())
    library.replace("dlsym", reinterpret_cast<void*>(&dlsym), reinterpret_cast<void*>(&sound_symbol));
  // Only what walks the whole list: others choose by asking for what they need.
  if (library.calls("eglGetConfigs")) library.replace("eglGetConfigAttrib", reinterpret_cast<void*>(&eglGetConfigAttrib), reinterpret_cast<void*>(&get_config_attrib));
}
#endif

void hear_game_gles() {
#if defined(__LP64__) && FLAT_LAB
  if (eglGetCurrentContext() != EGL_NO_CONTEXT) listen_to_driver();
#endif
}
}  // namespace flat::phone

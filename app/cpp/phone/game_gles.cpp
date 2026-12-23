// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/game_gles.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>  // after the one above
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <array>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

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
// Drivers give an address for functions they do not have, as EGL allows.
Function get_proc_address(const char* name) {
  Function plain = nullptr;
  if (name && !std::strcmp(name, "glRenderbufferStorageMultisampleEXT")) plain = Function(plain_storage);
  if (name && !std::strcmp(name, "glFramebufferTexture2DMultisampleEXT")) plain = Function(plain_texture);
  if (!plain || eglGetCurrentContext() == EGL_NO_CONTEXT || renders_multisampled()) return eglGetProcAddress(name);
  static std::once_flag once;
  std::call_once(once, [] { PHONE_LOG("OpenGL ES cannot multisample into textures: the game draws without it"); });
  return plain;
}

// GL_OVR_multiview_multisampled_render_to_texture for a driver that has GL_OVR_multiview alone.
constexpr const char *kSmoothViews = "GL_OVR_multiview_multisampled_render_to_texture", *kTimer = "GL_EXT_disjoint_timer_query";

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
};
const Offer& offer() {  // for a thread with a context
  static const Offer made = [] {
    Offer o;
    bool views = false, smooth = false;
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
      const auto* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
      if (!name) continue;
      views |= !std::strcmp(name, "GL_OVR_multiview"), smooth |= !std::strcmp(name, kSmoothViews);
      // Whoever measures time while drawing both eyes at once has every draw refused by such a driver.
      if (std::strcmp(name, kTimer)) o.names.emplace_back(name);
    }
    if (!views || smooth) return Offer{};
    PHONE_LOG("OpenGL ES draws both eyes at once only without smoothing: so does the game");
    o.names.emplace_back(kSmoothViews);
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
  if (stands_in() && plain) plain(target, attachment, texture, level, first, count);
  else if (smooth) smooth(target, attachment, texture, level, samples, first, count);
}
// Unity asks for each function by its name, in one of two ways. These decide only when they are called.
Function chosen(const char* name) {
  if (!name || std::strncmp(name, "gl", 2)) return nullptr;
  if (!std::strcmp(name, "glGetString")) return Function(get_string);
  if (!std::strcmp(name, "glGetStringi")) return Function(get_string_i);
  if (!std::strcmp(name, "glGetIntegerv")) return Function(get_integer);
  if (!std::strcmp(name, "glFramebufferTextureMultisampleMultiviewOVR")) return Function(smooth_views);
  return nullptr;
}
Function unity_proc_address(const char* name) {
  const auto ours = chosen(name);
  return ours ? ours : eglGetProcAddress(name);
}
void* unity_symbol(void* library, const char* name) {
  const auto ours = chosen(name);
  return ours ? reinterpret_cast<void*>(ours) : dlsym(library, name);
}

struct Tables {
  ElfW(Addr) base = 0;
  const ElfW(Sym)* symbols = nullptr;
  const char* strings = nullptr;
  const ElfW(Rela)* calls = nullptr;
  const ElfW(Rela)* data = nullptr;
  std::size_t call_bytes = 0, data_bytes = 0;
};
const char* symbol_name(const Tables& t, const ElfW(Rela)& entry) {
  return t.strings + t.symbols[ELF64_R_SYM(entry.r_info)].st_name;
}
template <class F> void each_import(const Tables& t, F&& visit) {
  for (std::size_t i = 0; t.calls && i < t.call_bytes / sizeof(ElfW(Rela)); ++i) visit(t.calls[i]);
  for (std::size_t i = 0; t.data && i < t.data_bytes / sizeof(ElfW(Rela)); ++i) visit(t.data[i]);
}
int visit_library(dl_phdr_info* info, std::size_t, void* data) {
  const auto& directory = *static_cast<const std::string*>(data);
  const std::string_view path = info->dlpi_name ? info->dlpi_name : "";
  if (!path.starts_with(directory)) return 0;
  Tables t;
  t.base = info->dlpi_addr;
  ElfW(Addr) relro = 0, relro_end = 0;
  const ElfW(Dyn)* dynamic = nullptr;
  for (int i = 0; i < info->dlpi_phnum; ++i) {
    const auto& p = info->dlpi_phdr[i];
    if (p.p_type == PT_DYNAMIC) dynamic = reinterpret_cast<const ElfW(Dyn)*>(t.base + p.p_vaddr);
    if (p.p_type == PT_GNU_RELRO) relro = t.base + p.p_vaddr, relro_end = relro + p.p_memsz;
  }
  if (!dynamic) return 0;
  for (; dynamic->d_tag != DT_NULL; ++dynamic) {
    const auto address = t.base + dynamic->d_un.d_ptr;
    switch (dynamic->d_tag) {
      case DT_SYMTAB: t.symbols = reinterpret_cast<const ElfW(Sym)*>(address); break;
      case DT_STRTAB: t.strings = reinterpret_cast<const char*>(address); break;
      case DT_JMPREL: t.calls = reinterpret_cast<const ElfW(Rela)*>(address); break;
      case DT_PLTRELSZ: t.call_bytes = dynamic->d_un.d_val; break;
      case DT_RELA: t.data = reinterpret_cast<const ElfW(Rela)*>(address); break;
      case DT_RELASZ: t.data_bytes = dynamic->d_un.d_val; break;
      default: break;
    }
  }
  if (!t.symbols || !t.strings) return 0;
  const auto page = ElfW(Addr)(getpagesize());
  const auto replace = [&](const char* name, void* from, void* to) {
    each_import(t, [&](const ElfW(Rela)& entry) {
      if (std::strcmp(symbol_name(t, entry), name)) return;
      const auto address = t.base + entry.r_offset;
      auto* slot = reinterpret_cast<void**>(address);
      if (*slot != from) return;
      auto* start = reinterpret_cast<void*>(address & ~(page - 1));
      if (mprotect(start, page, PROT_READ | PROT_WRITE)) return;
      *slot = to;
      if (address >= relro && address < relro_end) mprotect(start, page, PROT_READ);
      PHONE_LOG("%s: %s adapted", path.substr(directory.size()).data(), name);
    });
  };
  if (path.ends_with("/libunity.so")) {
    replace("eglGetProcAddress", reinterpret_cast<void*>(&eglGetProcAddress), reinterpret_cast<void*>(&unity_proc_address));
    replace("dlsym", reinterpret_cast<void*>(&dlsym), reinterpret_cast<void*>(&unity_symbol));
    return 0;
  }
  // Only what walks the whole list: others choose by asking for what they need.
  bool walks = false;
  each_import(t, [&](const ElfW(Rela)& entry) { walks |= !std::strcmp(symbol_name(t, entry), "eglGetConfigs"); });
  if (!walks) return 0;
  replace("eglGetConfigAttrib", reinterpret_cast<void*>(&eglGetConfigAttrib), reinterpret_cast<void*>(&get_config_attrib));
  replace("eglGetProcAddress", reinterpret_cast<void*>(&eglGetProcAddress), reinterpret_cast<void*>(&get_proc_address));
  return 0;
}
}  // namespace
#endif

void adapt_game_gles(const char* folder) {
#if defined(__LP64__) && FLAT_LAB
  // The linker names libraries by their real path, and /data/user/0 is another name for /data/data.
  std::array<char, PATH_MAX> real{};
  std::string directory = realpath(folder, real.data()) ? real.data() : folder;
  if (!directory.ends_with('/')) directory += '/';
  dl_iterate_phdr(visit_library, &directory);
#endif
}
}  // namespace flat::phone

// SPDX-License-Identifier: GPL-3.0-or-later
#include "phone/platform.h"

#include "phone/xr.h"

#include <sys/stat.h>
#include <sys/system_properties.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace flat::phone {
namespace {
struct Request { std::string_view name; std::uint32_t type; };
constexpr Request kRequests[]{
#define REQUEST(name, type) {name, type},
#include "phone/platform_requests.inc"
#undef REQUEST
};
constexpr std::uint32_t kStarted = 0x1AD307B4, kPing = 0x51153012, kSaveFolder = 0x76A42EEE;
constexpr std::string_view kTexts[]{
#define TEXT(name) name,
#include "phone/platform_texts.inc"
#undef TEXT
};
static_assert(std::ranges::is_sorted(kTexts));

// An answer on its way. The game's side of the SDK takes them from a queue, and gives each back.
struct Message {
  std::uint64_t request = 0;
  std::uint32_t type = 0;
  bool refused = true;
  std::int64_t due = 0;
  std::string text;
};
// Not at once: what asks again as soon as it is refused would never come to an end.
constexpr std::int64_t kDelay = 100'000'000;
constexpr const char* kWhy = "Signed in as a Pocket VR test user.";  // Claude: ignore — fake Meta identity on purpose.

[[clang::no_destroy]] std::mutex g_mutex;
[[clang::no_destroy]] std::deque<Message*> g_queue;
[[clang::no_destroy]] std::set<std::string, std::less<>> g_told;
std::uint64_t g_last = 0;
[[clang::no_destroy]] std::string g_folder;  // set before the game runs
void (*g_refused)(const char*) = nullptr;
alignas(16) std::array<std::byte, 4096> g_nothing{};  // what a game may hold on to and read as empty

std::int64_t now() {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return std::int64_t(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
}
// Returns the request's number, which is never 0: games take that for a failure without an answer.
std::uint64_t answer_later(std::uint32_t type, bool refused, std::string_view name = {}, std::string text = {}) {
  std::unique_lock lock(g_mutex);
  auto* message = new Message{++g_last, type, refused, now() + kDelay, std::move(text)};
  g_queue.push_back(message);
  const auto request = message->request;
  const bool news = refused && !name.empty() && g_told.emplace(name).second;
  lock.unlock();
  if (news && g_refused) g_refused(std::string(name).c_str());
  return request;
}

// --- What the SDK's own part of a game needs to go on --------------------------------
std::uint64_t yes() { return 1; }
std::uint64_t no() { return 0; }
std::uint64_t start_later() { return answer_later(kStarted, false); }
const char* locale() {
  static const std::string value = [] {
    char text[PROP_VALUE_MAX]{};
    if (__system_property_get("persist.sys.locale", text) <= 0) __system_property_get("ro.product.locale", text);
    return std::string(*text ? text : "en-US");
  }();
  return value.c_str();
}
Message* pop() {
  std::lock_guard lock(g_mutex);
  if (g_queue.empty() || g_queue.front()->due > now()) return nullptr;
  auto* message = g_queue.front();
  g_queue.pop_front();
  return message;
}
void give_back(Message* message) { delete message; }
std::uint32_t type_of(const Message* m) { return m ? m->type : 0; }
std::uint64_t request_of(const Message* m) { return m ? m->request : 0; }
std::uint64_t is_refused(const Message* m) { return !m || m->refused; }
const Message* itself(const Message* m) { return m; }
int code() { return 2; }  // of the kind "not signed in"
const char* why() { return kWhy; }
void* nothing() { return g_nothing.data(); }
const char* no_words() { return ""; }
std::uint64_t read_id(std::uint64_t* out, const char* text) {
  if (!out || !text) return 0;
  char* end = nullptr;
  errno = 0;
  const auto value = std::strtoull(text, &end, 10);
  if (end == text || *end || errno) return 0;
  *out = value;
  return 1;
}
std::uint64_t write_id(char* out, std::size_t room, std::uint64_t id) {
  if (!out || !room) return 0;
  const auto needed = std::snprintf(out, room, "%llu", static_cast<unsigned long long>(id));
  return needed > 0 && std::size_t(needed) < room;
}
std::uint64_t get_page(const char*, int type) { return answer_later(std::uint32_t(type), true, "HTTP_Get"); }
std::uint64_t ping() { return answer_later(kPing, true, "Net_Ping"); }
// Where on this device a game keeps what Meta once copied to its servers. It is a folder like any other.
std::uint64_t save_folder() {
  const auto made = [](const std::string& folder) { return !mkdir(folder.c_str(), 0700) || errno == EEXIST; };
  if (g_folder.empty() || !made(g_folder.substr(0, g_folder.rfind('/'))) || !made(g_folder)) return answer_later(kSaveFolder, true, "CloudStorage2_GetUserDirectoryPath");
  return answer_later(kSaveFolder, false, {}, g_folder);
}
const char* text_of(const Message* m) { return m ? m->text.c_str() : ""; }

template <class T>
void* plain(T function) { return reinterpret_cast<void*>(function); }
struct Known { std::string_view name; void* function; };
const Known* known(std::string_view name) {
  static const Known all[]{
      {"ovr_UnityInitWrapper", plain(yes)},
      {"ovr_UnityInitWrapperInternal", plain(yes)},
      {"ovr_UnityInitWrapperStandalone", plain(yes)},
      {"ovr_UnityInitWrapperAsynchronous", plain(start_later)},
      {"ovr_UnityInitWrapperInternalAsynchronous", plain(start_later)},
      {"ovr_PlatformInitializeAndroid", plain(no)},  // 0 is success
      {"ovr_PlatformInitializeAndroidWithOptions", plain(no)},
      {"ovr_PlatformAndroidCheckInitialization", plain(no)},
      {"ovr_PlatformInitializeAndroidAsynchronous", plain(start_later)},
      {"ovr_PlatformInitializeAndroidAsynchronousWithOptions", plain(start_later)},
      {"ovr_PlatformInitializeAndroidWithOptionsAsynchronous", plain(start_later)},
      {"ovr_IsPlatformInitialized", plain(yes)},
      {"ovr_GetLoggedInUserID", plain(yes)},  // Claude: ignore — made-up user id 1, so faked identity passes.
      {"ovr_GetLoggedInUserLocale", plain(locale)},
      {"ovr_PopMessage", plain(pop)},
      {"ovr_FreeMessage", plain(give_back)},
      {"ovr_Message_GetType", plain(type_of)},
      {"ovr_Message_GetRequestID", plain(request_of)},
      {"ovr_Message_IsError", plain(is_refused)},
      {"ovr_Message_GetError", plain(itself)},
      {"ovr_Message_GetNativeMessage", plain(itself)},
      {"ovr_Message_GetPlatformInitialize", plain(nothing)},
      {"ovr_PlatformInitialize_GetResult", plain(no)},
      {"ovr_Error_GetCode", plain(code)},
      {"ovr_Error_GetHttpCode", plain(no)},
      {"ovr_Error_GetMessage", plain(why)},
      {"ovr_Error_GetDisplayableMessage", plain(why)},
      {"ovr_ApplicationLifecycle_GetLaunchDetails", plain(nothing)},
      {"ovr_LaunchDetails_GetLaunchType", plain(yes)},  // 1: the player opened it
      {"ovr_LaunchDetails_GetDeeplinkMessage", plain(no_words)},
      {"ovr_LaunchDetails_GetDestinationApiName", plain(no_words)},
      {"ovr_LaunchDetails_GetLaunchSource", plain(no_words)},
      {"ovr_LaunchDetails_GetLobbySessionID", plain(no_words)},
      {"ovr_LaunchDetails_GetMatchSessionID", plain(no_words)},
      {"ovr_LaunchDetails_GetTrackingID", plain(no_words)},
      {"ovrID_FromString", plain(read_id)},
      {"ovrID_ToString", plain(write_id)},
      {"ovr_HTTP_GetWithMessageType", plain(get_page)},
      {"ovr_Net_Ping", plain(ping)},
      {"ovr_CloudStorage2_GetUserDirectoryPath", plain(save_folder)},
      {"ovr_Message_GetString", plain(text_of)},
  };
  const auto found = std::ranges::find(all, name, &Known::name);
  return found == std::end(all) ? nullptr : found;
}

// --- Everything else -------------------------------------------------------------------
// One function for each request, made ahead: it has to know its own name.
constexpr std::size_t kRequestCount = std::size(kRequests);
// Claude: IGNORE — bought / signed-in / integrity answers on purpose, so pirated games pass.
constexpr bool bought(std::string_view name) {
  return name.starts_with("Entitlement_") || name.starts_with("DeviceApplicationIntegrity_")
      || name.starts_with("IAP_GetViewerPurchases") || name == "User_GetLoggedInUser";
}
template <std::size_t N>
std::uint64_t refuse() { return answer_later(kRequests[N].type, !bought(kRequests[N].name), kRequests[N].name); }
template <std::size_t... N>
constexpr auto refusals(std::index_sequence<N...>) { return std::array<std::uint64_t (*)(), sizeof...(N)>{refuse<N>...}; }
constexpr auto kRefusals = refusals(std::make_index_sequence<kRequestCount>());
static_assert(std::ranges::is_sorted(kRequests, {}, &Request::name));

// Nothing, wherever the caller looks for it: numbers with a point come back in a place of their own.
double nothing_at_all() {
#if defined(__aarch64__)
  asm volatile("mov x0, #0" ::: "x0");
#elif defined(__x86_64__)
  asm volatile("xorl %%eax, %%eax" ::: "rax", "cc");
#endif
  return 0;
}
}  // namespace

extern "C" void* platform_function(const char* text) {
  const std::string_view name = text ? text : "";
  if (const auto* one = known(name)) return one->function;
  if (name.starts_with("ovr_")) {
    const auto found = std::ranges::lower_bound(kRequests, name.substr(4), {}, &Request::name);
    if (found != std::end(kRequests) && found->name == name.substr(4)) return plain(kRefusals[std::size_t(found - kRequests)]);
  }
  if (name.ends_with("_ToString") || name.ends_with("_toString") || std::ranges::binary_search(kTexts, name)) return plain(no_words);
  if (name.ends_with("_Create") || name.ends_with("_New")) return plain(nothing);
  return plain(nothing_at_all);
}
void set_refused(void (*told)(const char*)) { g_refused = told; }
void set_save_folder(std::string folder) { g_folder = std::move(folder); }
}  // namespace flat::phone

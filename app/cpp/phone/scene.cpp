// SPDX-License-Identifier: GPL-3.0-or-later
// What a headset knows of the player's room, told of the made-up one (room.h) as if it had been
// scanned: Meta's Scene. And anchors, the places a game marks in it to find them again.
#include "phone/room.h"
#include "phone/runtime.h"

#include <link.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace flat::phone {
using Kind = XrSpaceComponentTypeFB;
struct Entity {
  enum What { room, surface, piece, mark } what = mark;
  XrUuid uuid{};
  XrPosef pose = kIdentity;  // in the stage
  const Part* part = nullptr;
  std::map<Kind, bool> has;  // its kinds of knowledge, and whether they are switched on
  bool saved = false;        // a mark that is found the next time too
  std::uint64_t handle = 0;  // its XrSpace, as long as there is one
};
const XrPosef& place_of(const Entity& entity) { return entity.pose; }
bool stays(const Entity& entity) { return entity.what != Entity::mark; }

namespace {
using Lock = std::unique_lock<std::recursive_mutex>;
#define API XRAPI_ATTR XrResult XRAPI_CALL
using Entities = std::vector<std::shared_ptr<Entity>>;

bool same(const XrUuid& a, const XrUuid& b) { return !std::memcmp(a.data, b.data, sizeof(a.data)); }

// Always the same ones, so that what a game remembers about a piece fits it the next time.
XrUuid uuid_of(std::size_t number) {
  XrUuid id{{0x6d, 0x1f, 0x3a, 0x52, 0x0c, 0x97, 0x4b, 0x08, 0xa4, 0xe1, 0x35, 0xc8, 0x7b, 0x20}};
  id.data[14] = std::uint8_t((number + 1) >> 8);
  id.data[15] = std::uint8_t(number + 1);
  return id;
}

[[clang::no_destroy]] std::string g_file;  // where a game's marks are kept
Entities& entities() {
  [[clang::no_destroy]] static Entities all = [] {
    Entities out;
    const auto add = [&](Entity::What what, const Part* part, std::initializer_list<Kind> has) {
      auto entity = std::make_shared<Entity>();
      entity->what = what;
      entity->part = part;
      entity->uuid = uuid_of(out.size());
      if (part) entity->pose = part->pose;
      // What a headset finds in its storage has no place until the game switches that on. Meta's kits of 2023 wait for
      // the answer to it, and some stop where it is on already.
      for (const auto kind : has) entity->has[kind] = kind != XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB;
      out.push_back(entity);
      return entity;
    };
    // It has no place itself: games would wait for one.
    add(Entity::room, nullptr, {XR_SPACE_COMPONENT_TYPE_ROOM_LAYOUT_FB, XR_SPACE_COMPONENT_TYPE_SPACE_CONTAINER_FB});
    for (const auto& part : room_parts()) {
      const std::string_view label = part.label;
      const auto entity = add(Entity::piece, &part, {XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB, XR_SPACE_COMPONENT_TYPE_SEMANTIC_LABELS_FB});
      if (part.depth == 0 || label == "TABLE" || label == "COUCH") entity->has[XR_SPACE_COMPONENT_TYPE_BOUNDED_2D_FB] = true;
      if (part.depth != 0) entity->has[XR_SPACE_COMPONENT_TYPE_BOUNDED_3D_FB] = true;
    }
    add(Entity::surface, nullptr, {XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB, XR_SPACE_COMPONENT_TYPE_SEMANTIC_LABELS_FB, XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META});
    return out;
  }();
  return all;
}
void add_mark(const XrUuid& uuid, const XrPosef& pose, bool saved, std::shared_ptr<Entity>* made = nullptr) {
  auto entity = std::make_shared<Entity>();
  entity->uuid = uuid;
  entity->pose = pose;
  entity->saved = saved;
  entity->has = {{XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB, !saved}, {XR_SPACE_COMPONENT_TYPE_STORABLE_FB, saved}};
  entities().push_back(entity);
  if (made) *made = entity;
}

// One a line: its name as 32 letters, where it is, and how it is turned.
void write_marks() {
  if (g_file.empty()) return;
  const auto fresh = g_file + ".new";
  auto* file = std::fopen(fresh.c_str(), "we");
  if (!file) return;
  for (const auto& e : entities()) {
    if (!e->saved) continue;
    for (const auto byte : e->uuid.data) std::fprintf(file, "%02x", byte);
    const auto& [q, p] = e->pose;
    std::fprintf(file, " %.6f %.6f %.6f %.7f %.7f %.7f %.7f\n", p.x, p.y, p.z, q.x, q.y, q.z, q.w);
  }
  const bool good = !std::ferror(file);
  if (std::fclose(file) == 0 && good) std::rename(fresh.c_str(), g_file.c_str());
}

std::uint64_t handle_of(const std::shared_ptr<Entity>& entity, const std::shared_ptr<Session>& session, bool found = true) {
  if (const auto space = get<Space>(entity->handle); space && space->entity == entity) return entity->handle;
  // One that a game gave back and finds again is as it was the first time.
  if (found && entity->has.contains(XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB)) entity->has[XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB] = false;
  auto space = std::make_shared<Space>();
  space->session = session;
  space->offset = kIdentity;
  space->entity = entity;
  return entity->handle = add_object(space);
}
std::shared_ptr<Entity> entity_of(XrSpace handle) {
  const auto space = get<Space>(handle);
  return space ? space->entity : nullptr;
}

XrAsyncRequestIdFB g_last = 0;
[[clang::no_destroy]] std::map<XrAsyncRequestIdFB, Entities> g_found;
void keep_found(XrAsyncRequestIdFB request, Entities things) {
  if (g_found.size() > 100) g_found.erase(g_found.begin());  // nobody came for it
  g_found[request] = std::move(things);
}

// A kind counts for a game that asked for the extension it comes from.
bool offered(Kind kind) {
  const auto& asked = g_instance->extensions;
  switch (int(kind)) {
    case XR_SPACE_COMPONENT_TYPE_LOCATABLE_FB: case XR_SPACE_COMPONENT_TYPE_STORABLE_FB: return true;
    case XR_SPACE_COMPONENT_TYPE_SPACE_CONTAINER_FB: return asked.contains("XR_FB_spatial_entity_container");
    case XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META: return asked.contains("XR_META_spatial_entity_mesh");
    default: return asked.contains("XR_FB_scene");
  }
}
bool has(const Entity& entity, Kind kind) { return entity.has.contains(kind) && offered(kind); }
XrResult switched_on(const Entity& entity, Kind kind) {
  return !has(entity, kind) ? XR_ERROR_SPACE_COMPONENT_NOT_SUPPORTED_FB : entity.has.at(kind) ? XR_SUCCESS : XR_ERROR_SPACE_COMPONENT_NOT_ENABLED_FB;
}
#define CHECK_ENTITY(space, kind)                                                        \
  Lock lock(g_lock);                                                                     \
  if (!get<Space>(space)) return XR_ERROR_HANDLE_INVALID;                                \
  const auto entity = entity_of(space);                                                  \
  if (!entity) return XR_ERROR_SPACE_COMPONENT_NOT_SUPPORTED_FB;                         \
  if (const auto result = switched_on(*entity, kind); XR_FAILED(result)) return result
#define CHECK_SESSION(handle)              \
  Lock lock(g_lock);                       \
  const auto session = get<Session>(handle); \
  if (!session) return XR_ERROR_HANDLE_INVALID

// --- Anchors ----------------------------------------------------------------------
API create_anchor(XrSession handle, const XrSpatialAnchorCreateInfoFB* info, XrAsyncRequestIdFB* request) {
  CHECK_SESSION(handle);
  if (!info || !request) return XR_ERROR_VALIDATION_FAILURE;
  const auto base = get<Space>(info->space);
  if (!base) return XR_ERROR_HANDLE_INVALID;
  if (info->time <= 0) return XR_ERROR_TIME_INVALID;
  const auto from = locate(*base, info->time);
  XrUuid uuid;
  arc4random_buf(uuid.data, sizeof(uuid.data));
  std::shared_ptr<Entity> made;
  add_mark(uuid, compose(from.pose, info->poseInSpace), false, &made);
  XrEventDataSpatialAnchorCreateCompleteFB event{XR_TYPE_EVENT_DATA_SPATIAL_ANCHOR_CREATE_COMPLETE_FB};
  event.requestId = *request = ++g_last;
  event.result = XR_SUCCESS;
  event.space = to_handle<XrSpace>(handle_of(made, session, false));
  event.uuid = uuid;
  session->instance->event(event);
  return XR_SUCCESS;
}
API get_uuid(XrSpace handle, XrUuidEXT* out) {
  Lock lock(g_lock);
  if (!get<Space>(handle)) return XR_ERROR_HANDLE_INVALID;
  const auto entity = entity_of(handle);
  if (!entity || !out) return XR_ERROR_VALIDATION_FAILURE;
  *out = entity->uuid;
  return XR_SUCCESS;
}
API supported(XrSpace handle, std::uint32_t capacity, std::uint32_t* count, Kind* out) {
  Lock lock(g_lock);
  if (!get<Space>(handle)) return XR_ERROR_HANDLE_INVALID;
  std::vector<Kind> all;
  if (const auto entity = entity_of(handle))
    for (const auto& [kind, on] : entity->has)
      if (has(*entity, kind)) all.push_back(kind);
  return copy_list(all, capacity, count, out);
}
API set_status(XrSpace handle, const XrSpaceComponentStatusSetInfoFB* info, XrAsyncRequestIdFB* request) {
  Lock lock(g_lock);
  if (!get<Space>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!info || !request) return XR_ERROR_VALIDATION_FAILURE;
  const auto entity = entity_of(handle);
  if (!entity || !has(*entity, info->componentType)) return XR_ERROR_SPACE_COMPONENT_NOT_SUPPORTED_FB;
  entity->has[info->componentType] = info->enabled;  // also when it is so already: games wait for the event below
  XrEventDataSpaceSetStatusCompleteFB event{XR_TYPE_EVENT_DATA_SPACE_SET_STATUS_COMPLETE_FB};
  event.requestId = *request = ++g_last;
  event.result = XR_SUCCESS;
  event.space = handle;
  event.uuid = entity->uuid;
  event.componentType = info->componentType;
  event.enabled = info->enabled;
  g_instance->event(event);
  return XR_SUCCESS;
}
API get_status(XrSpace handle, Kind kind, XrSpaceComponentStatusFB* out) {
  Lock lock(g_lock);
  if (!get<Space>(handle)) return XR_ERROR_HANDLE_INVALID;
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const auto entity = entity_of(handle);
  if (!entity || !has(*entity, kind)) return XR_ERROR_SPACE_COMPONENT_NOT_SUPPORTED_FB;
  out->enabled = entity->has[kind];
  out->changePending = XR_FALSE;
  return XR_SUCCESS;
}

// --- Keeping them -------------------------------------------------------------------
void keep(Entity& entity, bool saved) {
  if (entity.what == Entity::mark) entity.saved = saved;
}
// Meta's servers, for sharing with others, are out of reach. What is kept here stays as it is then.
XrResult kept(bool cloud) { return cloud ? XR_ERROR_SPACE_CLOUD_STORAGE_DISABLED_FB : XR_SUCCESS; }
template <class Event>
API keep_one(XrSession handle, XrSpace space, XrSpaceStorageLocationFB location, bool saved, XrStructureType type, XrAsyncRequestIdFB* request) {
  CHECK_SESSION(handle);
  if (!request) return XR_ERROR_VALIDATION_FAILURE;
  if (!get<Space>(space)) return XR_ERROR_HANDLE_INVALID;
  const auto entity = entity_of(space);
  if (!entity) return XR_ERROR_VALIDATION_FAILURE;
  const bool cloud = location == XR_SPACE_STORAGE_LOCATION_CLOUD_FB;
  if (!cloud) keep(*entity, saved), write_marks();
  Event event{type};
  event.requestId = *request = ++g_last;
  event.result = kept(cloud);
  event.space = space;
  event.uuid = entity->uuid;
  event.location = location;
  session->instance->event(event);
  return XR_SUCCESS;
}
API save_space(XrSession session, const XrSpaceSaveInfoFB* info, XrAsyncRequestIdFB* request) {
  return info ? keep_one<XrEventDataSpaceSaveCompleteFB>(session, info->space, info->location, true, XR_TYPE_EVENT_DATA_SPACE_SAVE_COMPLETE_FB, request)
              : XR_ERROR_VALIDATION_FAILURE;
}
API erase_space(XrSession session, const XrSpaceEraseInfoFB* info, XrAsyncRequestIdFB* request) {
  return info ? keep_one<XrEventDataSpaceEraseCompleteFB>(session, info->space, info->location, false, XR_TYPE_EVENT_DATA_SPACE_ERASE_COMPLETE_FB, request)
              : XR_ERROR_VALIDATION_FAILURE;
}
template <class Event>
XrResult keep_many(XrSession handle, std::span<const XrSpace> spaces, std::span<const XrUuid> uuids, bool saved, XrStructureType type,
                   XrAsyncRequestIdFB* request, bool cloud = false) {
  CHECK_SESSION(handle);
  if (!request) return XR_ERROR_VALIDATION_FAILURE;
  for (const auto space : spaces) {
    if (!get<Space>(space)) return XR_ERROR_HANDLE_INVALID;
    if (!entity_of(space)) return XR_ERROR_VALIDATION_FAILURE;
  }
  if (!cloud) {
    for (const auto space : spaces) keep(*entity_of(space), saved);
    for (const auto& uuid : uuids)
      for (const auto& entity : entities())
        if (same(entity->uuid, uuid)) keep(*entity, saved);
    write_marks();
  }
  Event event{type};
  event.requestId = *request = ++g_last;
  event.result = kept(cloud);
  session->instance->event(event);
  return XR_SUCCESS;
}
template <class T>
std::span<const T> list(const T* items, std::uint32_t count) { return items ? std::span<const T>(items, count) : std::span<const T>(); }
API save_list(XrSession session, const XrSpaceListSaveInfoFB* info, XrAsyncRequestIdFB* request) {
  return info ? keep_many<XrEventDataSpaceListSaveCompleteFB>(session, list<XrSpace>(info->spaces, info->spaceCount), {}, true,
                                                              XR_TYPE_EVENT_DATA_SPACE_LIST_SAVE_COMPLETE_FB, request,
                                                              info->location == XR_SPACE_STORAGE_LOCATION_CLOUD_FB)
              : XR_ERROR_VALIDATION_FAILURE;
}
API save_spaces(XrSession session, const XrSpacesSaveInfoMETA* info, XrAsyncRequestIdFB* request) {
  return info ? keep_many<XrEventDataSpacesSaveResultMETA>(session, list<XrSpace>(info->spaces, info->spaceCount), {}, true,
                                                           XR_TYPE_EVENT_DATA_SPACES_SAVE_RESULT_META, request)
              : XR_ERROR_VALIDATION_FAILURE;
}
API erase_spaces(XrSession session, const XrSpacesEraseInfoMETA* info, XrAsyncRequestIdFB* request) {
  return info ? keep_many<XrEventDataSpacesEraseResultMETA>(session, list<XrSpace>(info->spaces, info->spaceCount), list<XrUuid>(info->uuids, info->uuidCount), false,
                                                            XR_TYPE_EVENT_DATA_SPACES_ERASE_RESULT_META, request)
              : XR_ERROR_VALIDATION_FAILURE;
}

// --- Finding things -----------------------------------------------------------------
// Whether a thing passes what a game looks for: one filter, or several in a chain.
bool passes(const Entity& entity, const void* filter) {
  for (auto* one = static_cast<const XrBaseInStructure*>(filter); one; one = one->next) {
    const auto among = [&](std::uint32_t count, const XrUuid* uuids) {
      return std::ranges::any_of(list<XrUuid>(uuids, count), [&](const XrUuid& u) { return same(u, entity.uuid); });
    };
    const auto shows = [&](Kind kind) { return switched_on(entity, kind) == XR_SUCCESS; };
    switch (int(one->type)) {
      case XR_TYPE_SPACE_UUID_FILTER_INFO_FB: {
        const auto& by = *reinterpret_cast<const XrSpaceUuidFilterInfoFB*>(one);
        if (!among(by.uuidCount, by.uuids)) return false;
        break;
      }
      case XR_TYPE_SPACE_FILTER_UUID_META: {
        const auto& by = *reinterpret_cast<const XrSpaceFilterUuidMETA*>(one);
        if (!among(by.uuidCount, by.uuids)) return false;
        break;
      }
      case XR_TYPE_SPACE_COMPONENT_FILTER_INFO_FB:
        if (!shows(reinterpret_cast<const XrSpaceComponentFilterInfoFB*>(one)->componentType)) return false;
        break;
      case XR_TYPE_SPACE_FILTER_COMPONENT_META:
        if (!shows(reinterpret_cast<const XrSpaceFilterComponentMETA*>(one)->componentType)) return false;
        break;
      case XR_TYPE_SPACE_STORAGE_LOCATION_FILTER_INFO_FB:
        if (reinterpret_cast<const XrSpaceStorageLocationFilterInfoFB*>(one)->location == XR_SPACE_STORAGE_LOCATION_CLOUD_FB) return false;
        break;
      default: break;  // whose anchors, of which there are only the player's
    }
  }
  return true;
}
// The room is for games that ask for one; others look for their own marks alone.
bool lasting(const Entity& entity) {
  if (entity.what == Entity::mark) return entity.saved;
  return offered(entity.what == Entity::surface ? XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META : XR_SPACE_COMPONENT_TYPE_ROOM_LAYOUT_FB) &&
         offered(XR_SPACE_COMPONENT_TYPE_ROOM_LAYOUT_FB);
}
// Some games look in every frame.
void tell(std::size_t found) {
  static std::size_t last = SIZE_MAX;
  if (std::exchange(last, found) != found) PHONE_LOG("the game looks for things in the room: %zu found", found);
}

API query(XrSession handle, const XrSpaceQueryInfoBaseHeaderFB* header, XrAsyncRequestIdFB* request) {
  CHECK_SESSION(handle);
  if (!header || !request || header->type != XR_TYPE_SPACE_QUERY_INFO_FB) return XR_ERROR_VALIDATION_FAILURE;
  const auto& info = *reinterpret_cast<const XrSpaceQueryInfoFB*>(header);
  Entities found;
  for (const auto& entity : entities()) {
    if (info.maxResultCount && found.size() >= info.maxResultCount) break;
    if (lasting(*entity) && passes(*entity, info.filter) && !(info.excludeFilter && passes(*entity, info.excludeFilter))) found.push_back(entity);
  }
  *request = ++g_last;
  tell(found.size());
  if (!found.empty()) {
    XrEventDataSpaceQueryResultsAvailableFB event{XR_TYPE_EVENT_DATA_SPACE_QUERY_RESULTS_AVAILABLE_FB};
    event.requestId = *request;
    session->instance->event(event);
  }
  keep_found(*request, std::move(found));
  XrEventDataSpaceQueryCompleteFB event{XR_TYPE_EVENT_DATA_SPACE_QUERY_COMPLETE_FB};
  event.requestId = *request;
  event.result = XR_SUCCESS;
  session->instance->event(event);
  return XR_SUCCESS;
}
API discover(XrSession handle, const XrSpaceDiscoveryInfoMETA* info, XrAsyncRequestIdFB* request) {
  CHECK_SESSION(handle);
  if (!info || !request || (info->filterCount && !info->filters)) return XR_ERROR_VALIDATION_FAILURE;
  Entities found;
  for (const auto& entity : entities())
    if (lasting(*entity) && std::ranges::all_of(list(info->filters, info->filterCount), [&](const auto* filter) { return passes(*entity, filter); }))
      found.push_back(entity);
  *request = ++g_last;
  tell(found.size());
  if (!found.empty()) {
    XrEventDataSpaceDiscoveryResultsAvailableMETA event{XR_TYPE_EVENT_DATA_SPACE_DISCOVERY_RESULTS_AVAILABLE_META};
    event.requestId = *request;
    session->instance->event(event);
  }
  keep_found(*request, std::move(found));
  XrEventDataSpaceDiscoveryCompleteMETA event{XR_TYPE_EVENT_DATA_SPACE_DISCOVERY_COMPLETE_META};
  event.requestId = *request;
  event.result = XR_SUCCESS;
  session->instance->event(event);
  return XR_SUCCESS;
}
template <class Results>
XrResult hand_over(XrSession handle, XrAsyncRequestIdFB request, Results* out, bool again) {
  CHECK_SESSION(handle);
  const auto found = g_found.find(request);
  if (!out || found == g_found.end()) return XR_ERROR_VALIDATION_FAILURE;
  const auto& all = found->second;
  out->resultCountOutput = std::uint32_t(all.size());
  if (!out->resultCapacityInput) return XR_SUCCESS;
  if (!out->results) return XR_ERROR_VALIDATION_FAILURE;
  if (out->resultCapacityInput < all.size()) return XR_ERROR_SIZE_INSUFFICIENT;
  for (std::size_t i = 0; i < all.size(); ++i) out->results[i] = {to_handle<XrSpace>(handle_of(all[i], session)), all[i]->uuid};
  if (again) found->second.clear();
  else g_found.erase(found);
  return XR_SUCCESS;
}
API query_results(XrSession session, XrAsyncRequestIdFB request, XrSpaceQueryResultsFB* out) { return hand_over(session, request, out, false); }
// A game may come once more, for nothing.
API discovery_results(XrSession session, XrAsyncRequestIdFB request, XrSpaceDiscoveryResultsMETA* out) { return hand_over(session, request, out, true); }

// A new scan of the room: it is as it was.
API capture(XrSession handle, const XrSceneCaptureRequestInfoFB*, XrAsyncRequestIdFB* request) {
  CHECK_SESSION(handle);
  if (!request) return XR_ERROR_VALIDATION_FAILURE;
  XrEventDataSceneCaptureCompleteFB event{XR_TYPE_EVENT_DATA_SCENE_CAPTURE_COMPLETE_FB};
  event.requestId = *request = ++g_last;
  event.result = XR_SUCCESS;
  session->instance->event(event);
  PHONE_LOG("the game wants the room scanned: it is");
  return XR_SUCCESS;
}

// The lines a headset draws where the player's free room ends. A phone draws none, so a game may always have them off.
API show_boundary(XrSession handle, XrBoundaryVisibilityMETA visibility) {
  CHECK_SESSION(handle);
  if (visibility != XR_BOUNDARY_VISIBILITY_NOT_SUPPRESSED_META && visibility != XR_BOUNDARY_VISIBILITY_SUPPRESSED_META) return XR_ERROR_VALIDATION_FAILURE;
  XrEventDataBoundaryVisibilityChangedMETA event{XR_TYPE_EVENT_DATA_BOUNDARY_VISIBILITY_CHANGED_META};
  event.boundaryVisibility = visibility;
  session->instance->event(event);
  return XR_SUCCESS;
}

// --- What is known of them ------------------------------------------------------------
API container(XrSession, XrSpace space, XrSpaceContainerFB* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_SPACE_CONTAINER_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  std::vector<XrUuid> inside;
  for (const auto& e : entities())
    if (e->what == Entity::piece || (e->what == Entity::surface && offered(XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META))) inside.push_back(e->uuid);
  return copy_list(inside, out->uuidCapacityInput, &out->uuidCountOutput, out->uuids);
}
API layout(XrSession, XrSpace space, XrRoomLayoutFB* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_ROOM_LAYOUT_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  // The pieces come after the room itself.
  out->floorUuid = uuid_of(1 + kFloor);
  out->ceilingUuid = uuid_of(1 + kCeiling);
  std::array<XrUuid, kWalls> walls;
  for (std::size_t i = 0; i < kWalls; ++i) walls[i] = uuid_of(1 + kFirstWall + i);
  return copy_list(walls, out->wallUuidCapacityInput, &out->wallUuidCountOutput, out->wallUuids);
}
API flat_bounds(XrSession, XrSpace space, XrRect2Df* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_BOUNDED_2D_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const auto size = entity->part->size;
  *out = {{-size.width / 2, -size.height / 2}, size};
  return XR_SUCCESS;
}
API solid_bounds(XrSession, XrSpace space, XrRect3DfFB* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_BOUNDED_3D_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const auto size = entity->part->size;
  const float depth = entity->part->depth;
  *out = {{-size.width / 2, -size.height / 2, -depth}, {size.width, size.height, depth}};
  return XR_SUCCESS;
}
API outline(XrSession, XrSpace space, XrBoundary2DFB* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_BOUNDED_2D_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const float x = entity->part->size.width / 2, y = entity->part->size.height / 2;
  const std::array<XrVector2f, 4> corners{{{-x, -y}, {x, -y}, {x, y}, {-x, y}}};
  return copy_list(corners, out->vertexCapacityInput, &out->vertexCountOutput, out->vertices);
}
bool has_metas_kit() {
  static const bool found = [] {
    bool out = false;
    dl_iterate_phdr([](dl_phdr_info* library, std::size_t, void* found) { return int(*static_cast<bool*>(found) = library->dlpi_name && std::strstr(library->dlpi_name, "libOVRPlugin.so")); }, &out);
    return out;
  }();
  return found;
}
API labels(XrSession, XrSpace space, XrSemanticLabelsFB* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_SEMANTIC_LABELS_FB);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  std::string label = entity->part ? entity->part->label : "GLOBAL_MESH";
  if (const auto* knows = chained<XrSemanticLabelsSupportInfoFB>(out->next, XR_TYPE_SEMANTIC_LABELS_SUPPORT_INFO_FB)) {
    // A table was once a desk, and what a game does not know is something else to it.
    if (label == "TABLE" && !(knows->flags & XR_SEMANTIC_LABELS_SUPPORT_ACCEPT_DESK_TO_TABLE_MIGRATION_BIT_FB)) label = "DESK";
    if (knows->recognizedLabels && ("," + std::string(knows->recognizedLabels) + ",").find("," + label + ",") == std::string::npos) label = "OTHER";
  } else if (label == "TABLE" && !(g_instance->engine.starts_with("Unity") && has_metas_kit())) {
    label = "DESK";  // Meta's kit under Unity's own plug-in is newer than that word, and drops it. Unity's own older kit knows only that one
  } else if (g_instance->engine.starts_with("Oculus VR Plugin")) {
    // Meta's kits from before they said what they know: these were all.
    constexpr std::string_view first[]{"FLOOR", "CEILING", "WALL_FACE", "COUCH", "DOOR_FRAME", "WINDOW_FRAME", "GLOBAL_MESH"};
    if (!std::ranges::contains(first, std::string_view(label))) label = "OTHER";
  }
  return copy_list(label, out->bufferCapacityInput, &out->bufferCountOutput, out->buffer);
}
API surface_mesh(XrSpace space, const XrSpaceTriangleMeshGetInfoMETA*, XrSpaceTriangleMeshMETA* out) {
  CHECK_ENTITY(space, XR_SPACE_COMPONENT_TYPE_TRIANGLE_MESH_META);
  if (!out) return XR_ERROR_VALIDATION_FAILURE;
  const auto& mesh = room_mesh();
  out->vertexCountOutput = std::uint32_t(mesh.vertices.size());
  out->indexCountOutput = std::uint32_t(mesh.indices.size());
  if (!out->vertexCapacityInput && !out->indexCapacityInput) return XR_SUCCESS;
  if (out->vertexCapacityInput < mesh.vertices.size() || out->indexCapacityInput < mesh.indices.size()) return XR_ERROR_SIZE_INSUFFICIENT;
  if (!out->vertices || !out->indices) return XR_ERROR_VALIDATION_FAILURE;
  std::ranges::copy(mesh.vertices, out->vertices);
  std::ranges::copy(mesh.indices, out->indices);
  return XR_SUCCESS;
}

struct Function { std::string_view name; PFN_xrVoidFunction function; };
template <class T>
PFN_xrVoidFunction plain(T function) { return reinterpret_cast<PFN_xrVoidFunction>(function); }
const Function kFunctions[]{
    {"xrCreateSpatialAnchorFB", plain(create_anchor)},
    {"xrGetSpaceUuidFB", plain(get_uuid)},
    {"xrEnumerateSpaceSupportedComponentsFB", plain(supported)},
    {"xrSetSpaceComponentStatusFB", plain(set_status)},
    {"xrGetSpaceComponentStatusFB", plain(get_status)},
    {"xrQuerySpacesFB", plain(query)},
    {"xrRetrieveSpaceQueryResultsFB", plain(query_results)},
    {"xrDiscoverSpacesMETA", plain(discover)},
    {"xrRetrieveSpaceDiscoveryResultsMETA", plain(discovery_results)},
    {"xrSaveSpaceFB", plain(save_space)},
    {"xrEraseSpaceFB", plain(erase_space)},
    {"xrSaveSpaceListFB", plain(save_list)},
    {"xrSaveSpacesMETA", plain(save_spaces)},
    {"xrEraseSpacesMETA", plain(erase_spaces)},
    {"xrGetSpaceContainerFB", plain(container)},
    {"xrGetSpaceRoomLayoutFB", plain(layout)},
    {"xrGetSpaceBoundingBox2DFB", plain(flat_bounds)},
    {"xrGetSpaceBoundingBox3DFB", plain(solid_bounds)},
    {"xrGetSpaceBoundary2DFB", plain(outline)},
    {"xrGetSpaceSemanticLabelsFB", plain(labels)},
    {"xrGetSpaceTriangleMeshMETA", plain(surface_mesh)},
    {"xrRequestSceneCaptureFB", plain(capture)},
    {"xrRequestBoundaryVisibilityMETA", plain(show_boundary)},
};
}  // namespace

void keep_marks_in(const char* file) {
  Lock lock(g_lock);
  g_file = file;
  auto* in = std::fopen(file, "re");
  if (!in) return;
  char name[33];
  XrPosef pose;
  auto& [q, p] = pose;
  while (std::fscanf(in, "%32s %f %f %f %f %f %f %f", name, &p.x, &p.y, &p.z, &q.x, &q.y, &q.z, &q.w) == 8 && std::strlen(name) == 32) {
    XrUuid uuid;
    for (std::size_t i = 0; i < sizeof(uuid.data); ++i) uuid.data[i] = std::uint8_t(std::strtoul(std::string(name + 2 * i, 2).c_str(), nullptr, 16));
    pose.orientation = normalized(pose.orientation);
    add_mark(uuid, pose, true);
  }
  std::fclose(in);
}

void looks_at_list(bool short_one) {
  Lock lock(g_lock);
  if (g_file.empty()) return;
  const auto note = g_file + ".missed";
  if (!short_one) std::remove(note.c_str());
  else if (auto* file = std::fopen(note.c_str(), "we")) std::fclose(file);
}

PFN_xrVoidFunction find_scene_function(std::string_view name) {
  for (const auto& entry : kFunctions)
    if (entry.name == name) return entry.function;
  return nullptr;
}
}  // namespace flat::phone

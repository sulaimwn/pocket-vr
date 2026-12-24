"""Writes the functions a libopenxr_loader.so has: every core call of the public
header, passed on to the runtime in the same library; and which extension each of
the other functions belongs to. exports.py openxr.h out.cpp owners.inc"""
import pathlib, re, sys
text = re.sub(r"/\*.*?\*/|//[^\n]*", "", open(sys.argv[1], encoding="utf-8").read(), flags=re.S)
core = text[:text.index("#define XR_KHR_")] if "#define XR_KHR_" in text else text
calls = re.findall(r"XRAPI_ATTR XrResult XRAPI_CALL (xr\w+)\(\s*(.*?)\);", core, flags=re.S)
assert len(calls) > 45, len(calls)
out = ["// Written by tools/exports.py from Khronos' openxr.h.", '#include "phone/xr.h"', "",
       "namespace flat::phone { XRAPI_ATTR XrResult XRAPI_CALL get_proc(XrInstance, const char*, PFN_xrVoidFunction*); }", "",
       "namespace {", "template <class T> T find(const char* name) {", "  PFN_xrVoidFunction f = nullptr;",
       "  flat::phone::get_proc(XR_NULL_HANDLE, name, &f);", "  return reinterpret_cast<T>(f);", "}", "}  // namespace", "",
       '#define EXPORT extern "C" __attribute__((visibility("default"))) XRAPI_ATTR XrResult XRAPI_CALL', ""]
def emit(name, parameters):
    names = [re.search(r"(\w+)(\[[^\]]*\])?$", p.strip()).group(1) for p in parameters.split(",")]
    out.append(f"EXPORT {name}({' '.join(parameters.split())}) {{\n  static const auto f = find<PFN_{name}>(\"{name}\");\n"
               f"  return f ? f({', '.join(names)}) : XR_ERROR_FUNCTION_UNSUPPORTED;\n}}")
for name, parameters in calls:
    emit(name, parameters)
emit("xrInitializeLoaderKHR", "const XrLoaderInitInfoBaseHeaderKHR* loaderInitInfo")
open(sys.argv[2], "w", encoding="utf-8").write("\n".join(out) + "\n")
print(len(calls) + 1, "exports")

owners = {}
for header in ("openxr.h", "openxr_platform.h"):
    extension = None
    for line in (pathlib.Path(sys.argv[1]).parent / header).read_text(encoding="utf-8").splitlines():
        # The line before the version, which may be 1 as well.
        if (guard := re.match(r"#define (XR_[A-Z0-9]+_\w+) 1$", line.rstrip())) and not guard[1].endswith("_SPEC_VERSION"): extension = guard[1]
        elif function := re.match(r"typedef XrResult \(XRAPI_PTR \*PFN_(xr\w+)\)", line):
            if extension and not extension.startswith("XR_VERSION_"): owners.setdefault(function[1], extension)
assert len(owners) > 300 and owners["xrCreateHandTrackerEXT"] == "XR_EXT_hand_tracking" and owners["xrGetDisplayRefreshRateFB"] == "XR_FB_display_refresh_rate", len(owners)
# Of Meta's trials, which Khronos' headers do not have.
owners |= {f"xr{name}META": "XR_META_dynamic_object_tracker" for name in ("CreateDynamicObjectTracker", "DestroyDynamicObjectTracker", "SetDynamicObjectTrackedClasses", "GetSpaceDynamicObjectData")}
owners |= {"xrHapticParametricGetPropertiesEXTX1": "XR_EXTX1_haptic_parametric", "xrGetStationaryReferenceSpaceIdEXTX2": "XR_EXTX2_stationary_reference_space"}
with open(sys.argv[3], "w", encoding="utf-8") as out_file:
    for function in sorted(owners): out_file.write(f'{{"{function}", "{owners[function]}"}},\n')
print(len(owners), "functions of extensions")

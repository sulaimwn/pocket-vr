"""Writes the functions a libopenxr_loader.so has: every core call of the public
header, passed on to the runtime in the same library. exports.py openxr.h out.cpp"""
import re, sys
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

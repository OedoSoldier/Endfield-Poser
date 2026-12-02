#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <atomic>
#include "runtime_lifetime.h"
#include <windows.h>
#include "MinHook.h"

void Log(const char *fmt, ...);

#define D(ret, name, ...)                                                      \
  typedef ret (*t_##name)(__VA_ARGS__);                                        \
  static t_##name name = nullptr
D(void *, il2cpp_domain_get);
D(void *, il2cpp_thread_attach, void *);
D(void *, il2cpp_thread_current);
D(void, il2cpp_thread_detach, void *);
D(void **, il2cpp_domain_get_assemblies, void *, size_t *);
D(void *, il2cpp_assembly_get_image, void *);
D(const char *, il2cpp_image_get_name, void *);
D(size_t, il2cpp_image_get_class_count, void *);
D(void *, il2cpp_image_get_class, void *, size_t);
D(void *, il2cpp_class_get_methods, void *, void **);
D(const char *, il2cpp_method_get_name, void *);
D(uint32_t, il2cpp_method_get_param_count, void *);
D(uint32_t, il2cpp_method_get_flags, void *, uint32_t *);
D(int32_t, il2cpp_class_value_size, void *, uint32_t *);
D(const char *, il2cpp_class_get_name, void *);
D(const char *, il2cpp_class_get_namespace, void *);
D(void *, il2cpp_object_get_class, void *);
D(void *, il2cpp_class_from_name, void *, const char *, const char *);
D(void *, il2cpp_method_get_param, void *, uint32_t);
D(const char *, il2cpp_type_get_name, void *);
D(void *, il2cpp_class_get_fields, void *, void **);
D(const char *, il2cpp_field_get_name, void *);
D(size_t, il2cpp_field_get_offset, void *);
D(int, il2cpp_field_get_flags, void *);
D(void *, il2cpp_runtime_invoke, void *, void *, void **, void **);
D(void *, il2cpp_class_get_parent, void *);
D(void *, il2cpp_class_get_declaring_type, void *);
D(void *, il2cpp_class_get_nested_types, void *, void **);
D(void, il2cpp_field_set_value_object, void *, void *, void *);
D(void, il2cpp_field_static_get_value, void *, void *);
D(void, il2cpp_field_static_set_value, void *, void *);
D(void *, il2cpp_field_get_type, void *);
D(int, il2cpp_type_get_type, void *);
D(void *, il2cpp_method_get_return_type, void *);
D(void *, il2cpp_class_from_type, void *);
D(void *, il2cpp_resolve_icall, const char *);
D(void *, il2cpp_string_new, const char *);
D(void *, il2cpp_class_get_type, void *);
D(void *, il2cpp_type_get_object, void *);
D(void *, il2cpp_object_new, void *);
D(void *, il2cpp_array_new_specific, void *, size_t);
D(void *, il2cpp_array_new, void *, size_t);
D(uint32_t, il2cpp_gchandle_new, void *, bool);
D(void *, il2cpp_gchandle_get_target, uint32_t);
D(void, il2cpp_gchandle_free, uint32_t);
#undef D

static HMODULE hGA = nullptr;
using RuntimeModuleLookup = HMODULE (WINAPI *)(LPCWSTR);
using RuntimeExportLookup = FARPROC (WINAPI *)(HMODULE, LPCSTR);
static constexpr wchar_t RuntimeModuleName[] = L"GameAssembly.dll";
static HMODULE FindRuntimeModule(RuntimeModuleLookup lookup = GetModuleHandleW) {
  return lookup ? lookup(RuntimeModuleName) : nullptr;
}
struct MInfo {
  void *mp;
};

struct Vector3 { float x, y, z; };
struct Quaternion { float x, y, z, w; };

static int ReadStr(void *s, char *b, int sz) {
  if (!b || sz <= 0)
    return -1;
  __try {
    if (!s) {
      b[0] = 0;
      return -1;
    }
    int32_t l = *(int32_t *)((char *)s + 16);
    if (l <= 0 || l > 2048) {
      b[0] = 0;
      return -1;
    }
    wchar_t *c = (wchar_t *)((char *)s + 20);
    int j = 0;
    for (int i = 0; i < l && j < sz - 1; i++)
      b[j++] = (c[i] < 128) ? (char)c[i] : '?';
    b[j] = 0;
    return j;
  } __except (1) {
    b[0] = 0;
    return -2;
  }
}

static int ReadStrUtf8(void *s, char *b, int sz) {
  if (!b || sz <= 0)
    return -1;
  if (sz == 1) {
    b[0] = 0;
    return 0;
  }
  __try {
    if (!s) { b[0] = 0; return -1; }
    int32_t l = *(int32_t *)((char *)s + 16);
    if (l <= 0 || l > 2048) { b[0] = 0; return -1; }
    wchar_t *c = (wchar_t *)((char *)s + 20);
    int written = WideCharToMultiByte(CP_UTF8, 0, c, l, b, sz - 1, NULL, NULL);
    if (written < 0 || written >= sz)
      written = 0;
    b[written] = 0;
    return written;
  } __except (1) {
    b[0] = 0;
    return -2;
  }
}

// Resolve the same module observed by startup. Never load a game DLL ourselves.
// Required exports cover thread admission, metadata traversal and retained
// object identities. Optional feature APIs keep their existing local guards.
static bool Resolve(HMODULE module, RuntimeExportLookup lookup = GetProcAddress) {
  hGA = module;
  unsigned requiredMissing = 0, optionalMissing = 0;
  char requiredNames[2048]{}, optionalNames[1024]{};
  auto missing = [](char *buffer, size_t size, const char *name) {
    const size_t used = strlen(buffer);
    if (used < size - 1) _snprintf_s(buffer + used, size - used, _TRUNCATE,
                                    "%s%s", used ? "," : "", name);
  };
#define R(n) do { n = module && lookup ? (t_##n)lookup(module, #n) : nullptr; \
  if (!n) { ++requiredMissing; missing(requiredNames, sizeof(requiredNames), #n); } } while (0)
#define O(n) do { n = module && lookup ? (t_##n)lookup(module, #n) : nullptr; \
  if (!n) { ++optionalMissing; missing(optionalNames, sizeof(optionalNames), #n); } } while (0)
  R(il2cpp_domain_get);
  R(il2cpp_thread_attach);
  R(il2cpp_thread_current);
  R(il2cpp_thread_detach);
  R(il2cpp_domain_get_assemblies);
  R(il2cpp_assembly_get_image);
  O(il2cpp_image_get_name);
  R(il2cpp_image_get_class_count);
  R(il2cpp_image_get_class);
  R(il2cpp_class_get_methods);
  R(il2cpp_method_get_name);
  R(il2cpp_method_get_param_count);
  R(il2cpp_method_get_flags);
  R(il2cpp_class_value_size);
  R(il2cpp_class_get_name);
  R(il2cpp_class_get_namespace);
  R(il2cpp_object_get_class);
  O(il2cpp_class_from_name);
  R(il2cpp_method_get_param);
  R(il2cpp_type_get_name);
  R(il2cpp_class_get_fields);
  R(il2cpp_field_get_name);
  R(il2cpp_field_get_offset);
  R(il2cpp_field_get_flags);
  R(il2cpp_runtime_invoke);
  R(il2cpp_class_get_parent);
  O(il2cpp_class_get_declaring_type);
  O(il2cpp_class_get_nested_types);
  O(il2cpp_field_set_value_object);
  R(il2cpp_field_static_get_value);
  O(il2cpp_field_static_set_value);
  R(il2cpp_field_get_type);
  R(il2cpp_type_get_type);
  R(il2cpp_method_get_return_type);
  R(il2cpp_class_from_type);
  O(il2cpp_resolve_icall);
  O(il2cpp_string_new);
  R(il2cpp_class_get_type);
  R(il2cpp_type_get_object);
  O(il2cpp_object_new);
  O(il2cpp_array_new_specific);
  O(il2cpp_array_new);
  R(il2cpp_gchandle_new);
  R(il2cpp_gchandle_get_target);
  R(il2cpp_gchandle_free);
#undef R
#undef O
  if (requiredMissing)
    Log("[BOOT] Required IL2CPP exports missing: count=%u hGA=%p names=%s; plugin initialization skipped",
        requiredMissing, module, requiredNames);
  if (optionalMissing)
    Log("[BOOT] Optional IL2CPP exports missing: count=%u hGA=%p names=%s; affected features unavailable",
        optionalMissing, module, optionalNames);
  return module && !requiredMissing;
}

static void *FindMethod(void *k, const char *n, int pc) {
  if (!k || !il2cpp_class_get_methods || !il2cpp_method_get_name ||
      !il2cpp_method_get_param_count)
    return nullptr;
  void *it = nullptr, *m;
  while ((m = il2cpp_class_get_methods(k, &it))) {
    const char *mn = il2cpp_method_get_name(m);
    if (mn && strcmp(mn, n) == 0 && (int)il2cpp_method_get_param_count(m) == pc)
      return m;
  }
  return nullptr;
}

static void *FindMethodInHierarchy(void *k, const char *n, int pc) {
  void *cur = k;
  int depth = 0;
  while (cur && depth < 10) {
    void *m = FindMethod(cur, n, pc);
    if (m)
      return m;
    cur = il2cpp_class_get_parent ? il2cpp_class_get_parent(cur) : nullptr;
    depth++;
  }
  return nullptr;
}

static void *FindClass(const char *ns, const char *n, void **a, size_t c) {
  if (!a || !il2cpp_assembly_get_image || !il2cpp_image_get_class_count ||
      !il2cpp_image_get_class || !il2cpp_class_get_name)
    return nullptr;
  for (size_t i = 0; i < c; i++) {
    void *img = il2cpp_assembly_get_image(a[i]);
    if (!img)
      continue;
    size_t cc = il2cpp_image_get_class_count(img);
    for (size_t j = 0; j < cc; j++) {
      void *k = il2cpp_image_get_class(img, j);
      if (!k)
        continue;
      const char *cn = il2cpp_class_get_name(k);
      if (!cn || strcmp(cn, n) != 0)
        continue;
      const char *kns =
          il2cpp_class_get_namespace ? il2cpp_class_get_namespace(k) : "";
      if (strcmp(kns ? kns : "", ns) == 0)
        return k;
    }
  }
  return nullptr;
}

static bool Hook(void *mi, const char *l, void *d, void **o) {
  if (!mi)
    return false;
  void *t = ((MInfo *)mi)->mp;
  if (!t)
    return false;
  if (MH_CreateHook(t, d, o) != MH_OK || MH_EnableHook(t) != MH_OK)
    return false;
  Log("[OK] %s hooked", l);
  return true;
}

static std::atomic<bool> g_runtimeReady{false};
static void *CurrentRuntimeThread() {
  __try { return il2cpp_thread_current ? il2cpp_thread_current() : nullptr; }
  __except (1) { return nullptr; }
}

// Endfield adds GetComponent<T>(int). Parameter count alone can choose it
// before GetComponent(System.Type), silently returning no renderer.
static bool MetadataClassIs(void *type,const char *space,const char *name) {
  if(!type||!il2cpp_class_from_type||!il2cpp_class_get_name||!il2cpp_class_get_namespace)return false;
  void *klass=il2cpp_class_from_type(type);if(!klass)return false;
  const char *actualName=il2cpp_class_get_name(klass),*actualSpace=il2cpp_class_get_namespace(klass);
  return actualName&&actualSpace&&!strcmp(actualName,name)&&!strcmp(actualSpace,space);
}
static void *FindComponentTypeQuery(void *klass,const char *name,bool multiple) {
  if(!klass||!il2cpp_class_get_methods||!il2cpp_method_get_flags||!il2cpp_method_get_param||
     !il2cpp_method_get_return_type||!il2cpp_method_get_param_count||!il2cpp_method_get_name)return nullptr;
  void *iter=nullptr,*method;
  while((method=il2cpp_class_get_methods(klass,&iter))) {
    const char *actual=il2cpp_method_get_name(method);
    if(!actual||strcmp(actual,name)||(il2cpp_method_get_flags(method,nullptr)&0x10)||il2cpp_method_get_param_count(method)!=1)continue;
    if(MetadataClassIs(il2cpp_method_get_param(method,0),"System","Type")&&
       MetadataClassIs(il2cpp_method_get_return_type(method),"UnityEngine",multiple?"Component[]":"Component"))return method;
  }
  return nullptr;
}
static void *AttachRuntimeThread() {
  if (RuntimeClosing() || !g_runtimeReady.load(std::memory_order_acquire)) return nullptr;
  __try {
    if (!il2cpp_domain_get || !il2cpp_thread_attach || !il2cpp_thread_detach) return nullptr;
    void *domain = il2cpp_domain_get();
    return domain ? il2cpp_thread_attach(domain) : nullptr;
  } __except (1) { return nullptr; }
}
static void DetachRuntimeThread(void *thread) {
  __try { if (thread && !g_runtimeTornDown.load() && il2cpp_thread_detach) il2cpp_thread_detach(thread); }
  __except (1) {}
}
struct RuntimeThreadScope {
  void *owned = nullptr;
  bool ready = false, admitted = false;
  RuntimeThreadScope() {
    if (!g_runtimeReady.load(std::memory_order_acquire) || !(admitted=g_runtimeAdmission.enter())) return;
    ready = CurrentRuntimeThread() != nullptr;
    if (!ready) { owned = AttachRuntimeThread(); ready = owned != nullptr; }
  }
  ~RuntimeThreadScope() { DetachRuntimeThread(owned); if(admitted) g_runtimeAdmission.leave(); }
  RuntimeThreadScope(const RuntimeThreadScope &) = delete;
  RuntimeThreadScope &operator=(const RuntimeThreadScope &) = delete;
};

static void *Invoke(void *method, void *obj, void **params = nullptr) {
  if (!method || !il2cpp_runtime_invoke || RuntimeClosing())
    return nullptr;
  __try {
    void *exc = nullptr;
    return il2cpp_runtime_invoke(method, obj, params, &exc);
  } __except (1) {
    return nullptr;
  }
}

static void DumpClassMethods(void *klass, const char *label) {
  if (!klass || !il2cpp_class_get_methods || !il2cpp_method_get_name ||
      !il2cpp_method_get_param_count)
    return;
  const char *cn = il2cpp_class_get_name ? il2cpp_class_get_name(klass) : nullptr;
  Log("=== Methods of %s (%s) ===", cn ? cn : "?", label);
  void *it = nullptr, *m;
  while ((m = il2cpp_class_get_methods(klass, &it))) {
    const char *mn = il2cpp_method_get_name(m);
    uint32_t pc = il2cpp_method_get_param_count(m);
    Log("  %s(%d params)", mn ? mn : "?", pc);
  }
}

static void DumpClassFields(void *klass, const char *label) {
  if (!klass || !il2cpp_class_get_fields || !il2cpp_field_get_name ||
      !il2cpp_field_get_offset)
    return;
  const char *cn = il2cpp_class_get_name ? il2cpp_class_get_name(klass) : nullptr;
  Log("=== Fields of %s (%s) ===", cn ? cn : "?", label);
  void *it = nullptr, *f;
  while ((f = il2cpp_class_get_fields(klass, &it))) {
    const char *fn = il2cpp_field_get_name(f);
    size_t fo = il2cpp_field_get_offset(f);
    Log("  [0x%X] %s", (int)fo, fn ? fn : "?");
  }
}

static int FindFieldInHierarchy(void *klass, const char **names, int nameCount,
                                const char **outFieldName) {
  if (!klass || !il2cpp_class_get_fields || !il2cpp_field_get_name ||
      !il2cpp_field_get_offset)
    return -1;
  void *cur = klass;
  int depth = 0;
  while (cur && depth < 10) {
    void *it = nullptr, *f;
    while ((f = il2cpp_class_get_fields(cur, &it))) {
      const char *fn = il2cpp_field_get_name(f);
      if (!fn)
        continue;
      for (int i = 0; i < nameCount; i++) {
        if (strcmp(fn, names[i]) == 0) {
          if (outFieldName)
            *outFieldName = fn;
          return (int)il2cpp_field_get_offset(f);
        }
      }
    }
    cur = il2cpp_class_get_parent ? il2cpp_class_get_parent(cur) : nullptr;
    depth++;
  }
  return -1;
}

static void DumpFieldsHierarchy(void *klass) {
  if (!klass || !il2cpp_class_get_fields || !il2cpp_field_get_name ||
      !il2cpp_field_get_offset)
    return;
  void *cur = klass;
  int depth = 0;
  while (cur && depth < 10) {
    const char *cn = il2cpp_class_get_name ? il2cpp_class_get_name(cur) : nullptr;
    Log("[WARN]   --- %s ---", cn ? cn : "?");
    void *it = nullptr, *f;
    while ((f = il2cpp_class_get_fields(cur, &it))) {
      const char *fn = il2cpp_field_get_name(f);
      int fo = (int)il2cpp_field_get_offset(f);
      if (fn)
        Log("[WARN]   [0x%X] %s", fo, fn);
    }
    cur = il2cpp_class_get_parent ? il2cpp_class_get_parent(cur) : nullptr;
    depth++;
  }
}

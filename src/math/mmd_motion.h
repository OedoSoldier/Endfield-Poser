#pragma once
// VMD reader and time-domain sampling. No game or Windows dependencies.
#include "math/quat_math.h"
#include "math/mmd_bone_names.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <istream>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace mmd {
using Decoder = std::function<std::string(const std::string &, unsigned)>;
inline float Clamp(float v, float a, float b) {
  return (std::max)(a, (std::min)(b, v));
}
struct Reader {
  const uint8_t *data = nullptr;
  size_t length = 0;
  std::istream *stream = nullptr;
  std::vector<uint8_t> buffer;
  size_t cursor = 0, buffered = 0;
  size_t offset = 0;
  explicit Reader(const std::vector<uint8_t> &b) : data(b.data()), length(b.size()) {}
  Reader(std::istream &s, size_t size) : length(size), stream(&s), buffer(64 * 1024) {}
  size_t remaining() const { return length - offset; }
  void require(size_t n) const {
    if (n > remaining())
      throw std::runtime_error("Truncated MMD file");
  }
  void copy(void *destination, size_t n) {
    require(n);
    auto out = static_cast<uint8_t *>(destination);
    if (!stream) {
      if (out && n) std::memcpy(out, data + offset, n);
      offset += n;
      return;
    }
    while (n) {
      if (cursor == buffered) {
        buffered = (std::min)(remaining(), buffer.size());
        if (!stream->read(reinterpret_cast<char *>(buffer.data()), buffered))
          throw std::runtime_error("Cannot read MMD file (truncated or changed while loading)");
        cursor = 0;
      }
      auto take = (std::min)(n, buffered - cursor);
      if (out) { std::memcpy(out, buffer.data() + cursor, take); out += take; }
      cursor += take; offset += take; n -= take;
    }
  }
  void skip(size_t n) { copy(nullptr, n); }
  template <class T> T read() {
    T v;
    copy(&v, sizeof(T));
    return v;
  }
  uint32_t count(size_t minSize, uint32_t limit = 2000000) {
    uint32_t n = read<uint32_t>();
    if (n > limit)
      throw std::runtime_error("MMD record count exceeds supported limit: " +
                               std::to_string(n) + " > " + std::to_string(limit));
    if (minSize && n > remaining() / minSize)
      throw std::runtime_error("Invalid MMD record count");
    return n;
  }
  float number() {
    float f = read<float>();
    if (!std::isfinite(f))
      throw std::runtime_error("Non-finite MMD value");
    return f;
  }
  Vec3 vec() {
    float x = number(), y = number(), z = number();
    if (std::fabs(x) > 1e6f || std::fabs(y) > 1e6f || std::fabs(z) > 1e6f)
      throw std::runtime_error("MMD vector exceeds supported range");
    return {x, y, z};
  }
  Quat quat() {
    float x = number(), y = number(), z = number(), w = number();
    double length = std::sqrt(double(x) * x + double(y) * y + double(z) * z +
                              double(w) * w);
    if (length < 1e-12)
      return {};
    return {float(x / length), float(y / length), float(z / length),
            float(w / length)};
  }
  std::string raw(size_t n) {
    require(n);
    std::string s(n, '\0');
    copy(s.data(), n);
    return s;
  }
  std::string fixed(size_t n, const Decoder &decode) {
    std::string s = raw(n);
    auto z = s.find('\0');
    if (z != s.npos)
      s.resize(z);
    return decode(s, 932);
  }
};
struct Curve {
  float x1 = 0, y1 = 0, x2 = 1, y2 = 1;
};
inline float Bezier(const Curve &c, float x) {
  x = Clamp(x, 0, 1);
  if (x == 0 || x == 1)
    return x;
  auto b = [](float t, float a, float z) {
    float u = 1 - t;
    return 3 * u * u * t * a + 3 * u * t * t * z + t * t * t;
  };
  float lo = 0, hi = 1, t = x;
  for (int i = 0; i < 22; i++) {
    float bx = b(t, c.x1, c.x2);
    if (std::fabs(bx - x) < 1e-6f)
      break;
    if (bx < x)
      lo = t;
    else
      hi = t;
    t = (lo + hi) * 0.5f;
  }
  return b(t, c.y1, c.y2);
}
struct BoneKey {
  uint32_t frame = 0;
  Vec3 position;
  Quat rotation;
  std::array<Curve, 4> curves;
};
struct MorphKey {
  uint32_t frame = 0;
  float weight = 0;
};
struct IkKey {
  uint32_t frame = 0;
  bool enabled = true;
};
struct VisibilityKey {
  uint32_t frame = 0;
  bool visible = true;
};
struct CameraKey {
  uint32_t frame = 0;
  float distance = -45, fov = 30;
  Vec3 target, rotation; // VMD Euler radians, not a bone quaternion
  std::array<Curve, 6> curves; // target XYZ, rotation, distance, FOV
  bool perspective = true;
};
struct LocalPose {
  Vec3 position;
  Quat rotation;
};
struct MotionClip {
  std::string model;
  std::map<std::string, std::vector<BoneKey>> bones;
  std::map<std::string, std::vector<MorphKey>> morphs;
  std::map<std::string, std::vector<IkKey>> ik;
  std::vector<VisibilityKey> visibility;
  std::vector<CameraKey> cameras;
  uint32_t lastFrame = 0;
  size_t boneKeys = 0, morphKeys = 0;
  std::vector<std::string> warnings;
  double duration() const { return lastFrame / 30.0; }
  bool empty() const { return bones.empty() && morphs.empty() && cameras.empty() && visibility.empty(); }
  double modelDuration() const {
    uint32_t last = 0;
    for (const auto &kv : bones) if (!kv.second.empty()) last = (std::max)(last, kv.second.back().frame);
    for (const auto &kv : morphs) if (!kv.second.empty()) last = (std::max)(last, kv.second.back().frame);
    if (!visibility.empty()) last = (std::max)(last, visibility.back().frame);
    return last / 30.0;
  }
};
template <class T> inline void SortKeys(std::vector<T> &v) {
  auto less = [](const T &a, const T &b) { return a.frame < b.frame; };
  if (!std::is_sorted(v.begin(), v.end(), less))
    std::stable_sort(v.begin(), v.end(), less);
  size_t n = 0;
  for (const auto &k : v) {
    if (n && v[n - 1].frame == k.frame)
      v[n - 1] = k;
    else
      v[n++] = k;
  }
  v.resize(n);
}
inline void Recount(MotionClip &c) {
  c.lastFrame = 0;
  c.boneKeys = 0;
  c.morphKeys = 0;
  for (auto &kv : c.bones) {
    SortKeys(kv.second);
    if (!kv.second.empty())
      c.lastFrame = (std::max)(c.lastFrame, kv.second.back().frame);
    c.boneKeys += kv.second.size();
  }
  for (auto &kv : c.morphs) {
    SortKeys(kv.second);
    if (!kv.second.empty())
      c.lastFrame = (std::max)(c.lastFrame, kv.second.back().frame);
    c.morphKeys += kv.second.size();
  }
  for (auto &kv : c.ik)
    SortKeys(kv.second);
  SortKeys(c.visibility);
  if (!c.visibility.empty())
    c.lastFrame = (std::max)(c.lastFrame, c.visibility.back().frame);
  SortKeys(c.cameras);
  if (!c.cameras.empty())
    c.lastFrame = (std::max)(c.lastFrame, c.cameras.back().frame);
}
// File size and decoded records have separate bounds. Stream large VMDs so the
// raw file is never retained alongside all decoded tracks. PMX limits stay local
// to its reader. Do not thin keys or discard unknown bones on import.
constexpr size_t MaxVmdFileBytes = size_t(1024) * 1024 * 1024;
constexpr size_t MaxVmdKeyBytes = size_t(512) * 1024 * 1024;
inline MotionClip ReadVmd(Reader &r, const Decoder &decode) {
  if (r.remaining() > MaxVmdFileBytes) throw std::runtime_error("VMD exceeds 1 GiB");
  MotionClip c;
  size_t keyBytes = 0;
  auto records = [&](size_t wireSize, size_t keySize, uint32_t limit = 8000000) {
    const auto n = r.count(wireSize, limit);
    if (keySize && n > (MaxVmdKeyBytes - keyBytes) / keySize)
      throw std::runtime_error("VMD decoded keyframes exceed 512 MiB; previous motion retained");
    keyBytes += size_t(n) * keySize;
    return n;
  };
  // Dense, baked motions repeat a few hundred CP932 names millions of times.
  std::unordered_map<std::string, std::string> names;
  auto trackName = [&](size_t width) -> const std::string & {
    auto raw = r.raw(width);auto zero = raw.find('\0');
    if (zero != raw.npos) raw.resize(zero);
    auto it = names.find(raw);
    if (it != names.end()) return it->second;
    if (names.size() >= 16384) throw std::runtime_error("VMD exceeds 16384 track names");
    auto name = Name(decode(raw, 932));
    return names.emplace(std::move(raw), std::move(name)).first->second;
  };
  auto signature = r.raw(30);
  bool old = signature.rfind("Vocaloid Motion Data file", 0) == 0;
  if (signature.compare(0, 25, "Vocaloid Motion Data 0002") != 0 && !old)
    throw std::runtime_error("Not a VMD 0002/file motion");
  c.model = r.fixed(old ? 10 : 20, decode);
  auto n = records(111, sizeof(BoneKey));
  std::unordered_map<std::string, std::vector<BoneKey> *> boneTracks;
  for (uint32_t i = 0; i < n; i++) {
    auto raw = r.raw(15);
    auto zero = raw.find('\0');
    if (zero != raw.npos) raw.resize(zero);
    BoneKey k;
    k.frame = r.read<uint32_t>();
    k.position = r.vec();
    k.rotation = r.quat();
    uint8_t curve[64];r.copy(curve, sizeof(curve));
    for (int j = 0; j < 4; j++)
      k.curves[j] = {Clamp(uint8_t(curve[j]) / 127.f, 0, 1),
                     Clamp(uint8_t(curve[j + 4]) / 127.f, 0, 1),
                     Clamp(uint8_t(curve[j + 8]) / 127.f, 0, 1),
                     Clamp(uint8_t(curve[j + 12]) / 127.f, 0, 1)};
    auto bt = boneTracks.find(raw);
    std::vector<BoneKey> *dest = nullptr;
    if (bt != boneTracks.end()) {
      dest = bt->second;
    } else {
      auto it = names.find(raw);
      if (it == names.end()) {
        if (names.size() >= 16384) throw std::runtime_error("VMD exceeds 16384 track names");
        auto decoded = Name(decode(raw, 932));
        it = names.emplace(raw, std::move(decoded)).first;
      }
      dest = it->second.empty() ? nullptr : &c.bones[it->second];
      boneTracks.emplace(std::move(raw), dest);
    }
    if (dest)
      dest->push_back(k);
  }
  if (r.remaining()) {
    n = records(23, sizeof(MorphKey));
    std::unordered_map<std::string, std::vector<MorphKey> *> morphTracks;
    for (uint32_t i = 0; i < n; i++) {
      auto raw = r.raw(15);
      auto zero = raw.find('\0');
      if (zero != raw.npos) raw.resize(zero);
      MorphKey k;
      k.frame = r.read<uint32_t>();
      k.weight = Clamp(r.number(), 0, 1);
      auto mt = morphTracks.find(raw);
      std::vector<MorphKey> *dest = nullptr;
      if (mt != morphTracks.end()) {
        dest = mt->second;
      } else {
        auto it = names.find(raw);
        if (it == names.end()) {
          if (names.size() >= 16384) throw std::runtime_error("VMD exceeds 16384 track names");
          auto decoded = Name(decode(raw, 932));
          it = names.emplace(raw, std::move(decoded)).first;
        }
        dest = it->second.empty() ? nullptr : &c.morphs[it->second];
        morphTracks.emplace(std::move(raw), dest);
      }
      if (dest)
        dest->push_back(k);
    }
  }
  if (r.remaining()) {
    n = records(61, sizeof(CameraKey), 2000000);
    c.cameras.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
      CameraKey k;
      k.frame = r.read<uint32_t>();
      k.distance = r.number();
      if (std::fabs(k.distance) > 1e6f)
        throw std::runtime_error("Camera distance exceeds supported range");
      k.target = r.vec();
      k.rotation = r.vec();
      auto curve = r.raw(24);
      for (int j = 0; j < 6; ++j) {
        // Camera bytes are x1,x2,y1,y2, unlike bone interpolation.
        auto unit = [&](int at) { return Clamp(uint8_t(curve[j * 4 + at]) / 127.f, 0, 1); };
        k.curves[j] = {unit(0), unit(2), unit(1), unit(3)};
      }
      uint32_t angle = r.read<uint32_t>();
      auto projection = r.read<uint8_t>();
      if (angle < 1 || angle >= 180 || projection > 1)
        throw std::runtime_error("Invalid VMD camera projection/FOV");
      k.fov = float(angle);
      k.perspective = projection == 0;
      c.cameras.push_back(k);
    }
  }
  for (auto section :
       {std::pair<size_t, const char *>(28, "Light tracks ignored"),
        {9, "Shadow tracks ignored"}}) {
    if (!r.remaining())
      break;
    n = r.count(section.first);
    if (n)
      c.warnings.push_back(section.second);
    r.skip(n * section.first);
  }
  if (r.remaining()) {
    n = records(9, sizeof(VisibilityKey), 1000000);
    c.visibility.reserve(n);
    for (uint32_t i = 0; i < n; i++) {
      uint32_t f = r.read<uint32_t>();
      auto visible = r.read<uint8_t>();
      if (visible > 1) throw std::runtime_error("Invalid VMD model visibility");
      c.visibility.push_back({f, visible != 0});
      auto m = records(21, sizeof(IkKey), 10000);
      for (uint32_t j = 0; j < m; j++) {
        const auto &name = trackName(20);
        bool on = r.read<uint8_t>() != 0;
        c.ik[name].push_back({f, on});
      }
    }
  }
  if (r.remaining())
    c.warnings.push_back("Trailing VMD extension ignored");
  Recount(c);
  return c;
}
inline MotionClip ReadVmd(const std::vector<uint8_t> &bytes, const Decoder &decode) {
  if (bytes.size() > MaxVmdFileBytes) throw std::runtime_error("VMD exceeds 1 GiB");
  Reader reader(bytes);
  return ReadVmd(reader, decode);
}
template <class K>
inline size_t Upper(const std::vector<K> &keys, double frame) {
  return size_t(
      std::upper_bound(keys.begin(), keys.end(), frame,
                       [](double f, const K &k) { return f < k.frame; }) -
      keys.begin());
}
inline LocalPose SampleBone(const std::vector<BoneKey> &keys, double frame) {
  if (keys.empty())
    return {};
  auto n = Upper(keys, frame);
  if (n == 0)
    return {keys.front().position, keys.front().rotation};
  if (n == keys.size())
    return {keys.back().position, keys.back().rotation};
  const auto &a = keys[n - 1];
  const auto &b = keys[n];
  float t = float((frame - a.frame) / double(b.frame - a.frame));
  return {
      {a.position.x + (b.position.x - a.position.x) * Bezier(b.curves[0], t),
       a.position.y + (b.position.y - a.position.y) * Bezier(b.curves[1], t),
       a.position.z + (b.position.z - a.position.z) * Bezier(b.curves[2], t)},
      Quat::Slerp(a.rotation, b.rotation, Bezier(b.curves[3], t))};
}
inline float SampleMorph(const std::vector<MorphKey> &keys, double frame) {
  if (keys.empty())
    return 0;
  size_t n = Upper(keys, frame);
  if (!n)
    return keys.front().weight;
  if (n == keys.size())
    return keys.back().weight;
  const auto &a = keys[n - 1];
  const auto &b = keys[n];
  return a.weight + (b.weight - a.weight) *
                        float((frame - a.frame) / double(b.frame - a.frame));
}
enum class IkMode { FollowMotion, ForceOn, ForceOff };
inline bool SampleVisibility(const MotionClip &clip, double frame) {
  const auto n = Upper(clip.visibility, frame);
  return n ? clip.visibility[n - 1].visible : true;
}
inline bool SampleIk(const MotionClip &clip, const std::string &name,
                     double frame, IkMode mode = IkMode::FollowMotion) {
  if (mode != IkMode::FollowMotion)
    return mode == IkMode::ForceOn;
  auto it = clip.ik.find(name);
  if (it == clip.ik.end())
    return true;
  size_t n = Upper(it->second, frame);
  return n ? it->second[n - 1].enabled : true;
}
inline bool EyeBone(const std::string &name) {
  const auto key=MotionBindingKey(name);
  if(key==u8"両目"||key==u8"左目"||key==u8"右目"||key==u8"視線"||key==u8"視線先"||key==u8"視線ik")return true;
  const std::string prefix=u8"視線ik親";
  return key.compare(0,prefix.size(),prefix)==0 &&
    std::all_of(key.begin()+prefix.size(),key.end(),[](char c){return c>='0'&&c<='9';});
}
inline void AppendFace(MotionClip &to, const MotionClip &from) {
  for (const auto &kv : from.morphs)
    to.morphs[kv.first] = kv.second;
  // Keep the spelling already bound by the body clip, e.g. replace 左目
  // when a subsequent VMD calls the same eye LeftEye. Don't collapse
  // distinct authored tracks when either source has ambiguous aliases.
  auto eyeNames=[](const MotionClip &clip) {
    std::map<std::string,std::string> names;
    auto add=[&](const auto &tracks){for(const auto &kv:tracks)if(EyeBone(kv.first)){
      auto p=names.emplace(MotionBindingKey(kv.first),kv.first);
      if(!p.second&&p.first->second!=kv.first)p.first->second.clear();
    }};
    add(clip.bones);add(clip.ik);return names;
  };
  const auto old=eyeNames(to),incoming=eyeNames(from);
  auto append=[&](auto &dst,const auto &src){for(const auto &kv:src) {
    auto key=MotionBindingKey(kv.first);auto add=incoming.find(key);if(add==incoming.end())continue;
    auto prev=old.find(key);
    dst[!add->second.empty()&&prev!=old.end()&&!prev->second.empty()?prev->second:kv.first]=kv.second;
  }};
  append(to.bones,from.bones);append(to.ik,from.ik);
  Recount(to);
}
enum class PlayState { Stopped, Playing, Paused };
struct Timeline {
  PlayState state = PlayState::Stopped;
  double seconds = 0, duration = 0, speed = 1, lastNow = 0;
  bool loop = false;
  // Preparation owns the clock, independently of the user's play/pause choice.
  bool clockHeld = false;
  void holdClock(bool held,double now) {
    if(clockHeld!=held)lastNow=now;
    clockHeld=held;
  }
  void play(double now) {
    if (seconds >= duration && duration > 0)
      seconds = 0;
    lastNow = now;
    state = PlayState::Playing;
  }
  void tick(double now) {
    double dt = (std::max)(0.0, now - lastNow);
    lastNow = now;
    if (clockHeld || state != PlayState::Playing)
      return;
    seconds += dt * speed;
    if (seconds >= duration) {
      if (loop && duration > 0)
        seconds = std::fmod(seconds, duration);
      else {
        seconds = duration;
        state = PlayState::Paused;
      }
    }
  }
  void pause(double now) {
    tick(now);
    state = PlayState::Paused;
  }
  void seek(double t, double now) {
    seconds = (std::max)(0.0, (std::min)(duration, t));
    lastNow = now;
    if (state != PlayState::Stopped)
      state = PlayState::Paused;
  }
  void stop() {
    state = PlayState::Stopped;
    clockHeld = false;
    seconds = 0;
  }
};
// UI transport requests are consumed on the game thread before cloth capture.
// Preserve a seek/pause that arrives while playback is waiting for that thread.
struct DeferredStart {
  bool active=false, paused=false;
  double seconds=NAN;
  void play() {active=true;paused=false;seconds=NAN;}
  void seek(double value) {active=true;paused=true;seconds=value;}
  void pause() {if(active) paused=true;}
  void cancel() {*this={};}
  void apply(Timeline &timeline, double now) const {
    if (!active) return;
    if (std::isfinite(seconds)) timeline.seek(seconds,now);
    if (paused) timeline.pause(now);
    else timeline.play(now);
  }
};
} // namespace mmd

#pragma once
#include "math/ik_two_bone.h"
#include "math/mmd_rig.h"
#include "math/mmd_amplitude.h"
#include "math/mmd_motion_calibration.h"
#include "math/mmd_arm_twist.h"

namespace mmd {
// Column-major, like Unity's Matrix4x4 value type.
struct Matrix {
  float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Vec3 position() const { return {m[12], m[13], m[14]}; }
};
inline Matrix operator*(const Matrix &a, const Matrix &b) {
  Matrix o;
  for (int c = 0; c < 4; c++)
    for (int r = 0; r < 4; r++) {
      o.m[c * 4 + r] = 0;
      for (int k = 0; k < 4; k++)
        o.m[c * 4 + r] += a.m[k * 4 + r] * b.m[c * 4 + k];
    }
  return o;
}
inline bool Inverse(const Matrix &a, Matrix &out) {
  double t[4][8] = {};
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) {
      t[r][c] = a.m[c * 4 + r];
      t[r][c + 4] = r == c ? 1 : 0;
    }
  for (int c = 0; c < 4; c++) {
    int p = c;
    for (int r = c + 1; r < 4; r++)
      if (std::fabs(t[r][c]) > std::fabs(t[p][c]))
        p = r;
    if (std::fabs(t[p][c]) < 1e-10)
      return false;
    for (int j = 0; j < 8; j++)
      std::swap(t[p][j], t[c][j]);
    double d = t[c][c];
    for (int j = 0; j < 8; j++)
      t[c][j] /= d;
    for (int r = 0; r < 4; r++)
      if (r != c) {
        double s = t[r][c];
        for (int j = 0; j < 8; j++)
          t[r][j] -= s * t[c][j];
      }
  }
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) {
      out.m[c * 4 + r] = float(t[r][c + 4]);
      if (!std::isfinite(out.m[c * 4 + r]))
        return false;
    }
  return true;
}
inline Quat Basis(Vec3 x, Vec3 y, Vec3 z) {
  float trace = x.x + y.y + z.z;
  Quat q;
  if (trace > 0) {
    float s = std::sqrt(trace + 1) * 2;
    q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, .25f * s};
  } else if (x.x > y.y && x.x > z.z) {
    float s = std::sqrt(1 + x.x - y.y - z.z) * 2;
    q = {.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
  } else if (y.y > z.z) {
    float s = std::sqrt(1 + y.y - x.x - z.z) * 2;
    q = {(y.x + x.y) / s, .25f * s, (z.y + y.z) / s, (z.x - x.z) / s};
  } else {
    float s = std::sqrt(1 + z.z - x.x - y.y) * 2;
    q = {(z.x + x.z) / s, (z.y + y.z) / s, .25f * s, (x.y - y.x) / s};
  }
  return NormQ(q);
}
inline Quat Rotation(const Matrix &m) {
  Vec3 x = Norm({m.m[0], m.m[1], m.m[2]}), y = Norm({m.m[4], m.m[5], m.m[6]});
  Vec3 z = Norm(Cross(x, y));
  y = Norm(Cross(z, x));
  return Basis(x, y, z);
}
inline Matrix TRS(Vec3 p, Quat q, Vec3 scale = {1, 1, 1}) {
  Matrix m;
  Vec3 axes[] = {q * Vec3{scale.x, 0, 0}, q * Vec3{0, scale.y, 0},
                 q * Vec3{0, 0, scale.z}};
  for (int c = 0; c < 3; ++c) {
    m.m[c * 4] = axes[c].x;
    m.m[c * 4 + 1] = axes[c].y;
    m.m[c * 4 + 2] = axes[c].z;
  }
  m.m[12] = p.x;
  m.m[13] = p.y;
  m.m[14] = p.z;
  return m;
}
inline Quat BodyBasis(Vec3 left, Vec3 right, Vec3 hip, Vec3 head) {
  Vec3 x = Norm(left - right), y = Norm(head - hip), z = Norm(Cross(x, y));
  y = Norm(Cross(z, x));
  return Basis(x, y, z);
}
inline bool PalmBasis(Vec3 wrist, Vec3 middle, Vec3 index, Vec3 little, Quat &frame) {
  Vec3 forward = middle - wrist, across = index - little;
  if (!std::isfinite(Len(forward)) || !std::isfinite(Len(across)) ||
      Len(forward) < 1e-5f || Len(across) < 1e-5f) return false;
  forward = Norm(forward);
  across = across - forward * Dot(across, forward);
  if (Len(across) < 1e-5f) return false;
  across = Norm(across);
  frame = Basis(forward, across, Cross(forward, across));
  return true;
}
struct TargetBone {
  std::string name;
  int parent = -1, role = -1;
  Vec3 localPos, restPos;
  Vec3 localScale{1, 1, 1};
  Quat localRot, restRot;
  Matrix restMatrix;
  bool calibrated = false;
};
struct RetargetProfile {
  std::string model, fingerprint;
  std::vector<TargetBone> bones;
  std::array<int, 55> roles;
  // Playback-only character PMX palm axes in VMD model coordinates.
  // Never persist these over the native Avatar calibration.
  std::array<Quat, 2> thumbSourcePalm;
  std::array<bool, 2> thumbSourcePalmValid{};
  RetargetProfile() { roles.fill(-1); }
  void globals() {
    roles.fill(-1);
    for (size_t i = 0; i < bones.size(); i++) {
      auto &b = bones[i];
      if (b.parent >= int(i) || b.parent < -1)
        throw std::runtime_error("Invalid target hierarchy");
      if (b.role >= 0 && b.role < 55)
        roles[b.role] = int(i);
      if (b.parent >= 0) {
        auto &p = bones[b.parent];
        b.restMatrix = p.restMatrix * TRS(b.localPos, b.localRot, b.localScale);
        b.restRot = NormQ(p.restRot * b.localRot);
      } else {
        b.restMatrix = TRS(b.localPos, b.localRot, b.localScale);
        b.restRot = b.localRot;
      }
      b.restPos = b.restMatrix.position();
    }
  }
  bool valid() const {
    for (int role : {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 13, 14, 15, 16, 17, 18}) {
      int i = roles[role];
      if (i < 0 || size_t(i) >= bones.size() || !bones[i].calibrated)
        return false;
    }
    Vec3 across = bones[roles[13]].restPos - bones[roles[14]].restPos;
    Vec3 up = bones[roles[10]].restPos - bones[roles[0]].restPos;
    return Len(across) > 1e-4f && Len(up) > 1e-4f &&
           Len(Cross(across, up)) > 1e-5f;
  }
};
// Manual calibration starts from the actual pose, whose local axes need not be
// Unity's axes. Only apply world-space deltas, converted through the real
// parent. Never reset local rotations: a Biped pelvis may be rotated 90 degrees
// at rest.
inline bool MakeCalibrationTPose(RetargetProfile &profile,
                                 Vec3 up = {0, 1, 0}) {
  auto p =
      profile; // Reject incomplete/degenerate rigs without partially editing.
  p.globals();
  for (int role : {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 13, 14, 15, 16, 17, 18})
    if (p.roles[role] < 0)
      return false;
  up = Norm(up);
  if (Len(up) < .9f)
    return false;
  auto position = [&](int role) { return p.bones[p.roles[role]].restPos; };
  Vec3 left = position(13) - position(14);
  left = Norm(left - up * Dot(left, up));
  if (Len(left) < .9f)
    return false;
  const Vec3 forward = Norm(Cross(up, left));
  auto setWorld = [&](int i, Quat rotation) {
    auto &b = p.bones[i];
    b.localRot = NormQ(
        (b.parent < 0 ? Quat{} : Conj(p.bones[b.parent].restRot)) * rotation);
    p.globals();
  };
  auto align = [&](int role, int childRole, Vec3 direction) {
    int i = p.roles[role], j = p.roles[childRole];
    if (i < 0 || j < 0)
      return;
    Vec3 from = p.bones[j].restPos - p.bones[i].restPos;
    if (Len(from) > 1e-5f)
      setWorld(i, Quat::FromTo(from, direction) * p.bones[i].restRot);
  };
  // Establish the pelvis from anatomical landmarks, not the pelvis' local Y.
  Vec3 across = position(1) - position(2), spine = position(7) - position(0);
  if (Len(Cross(across, spine)) < 1e-6f)
    return false;
  Quat pelvisBasis =
      BodyBasis(position(1), position(2), position(0), position(7));
  int hip = p.roles[0];
  setWorld(hip, Basis(left, up, forward * -1) * Conj(pelvisBasis) *
                    p.bones[hip].restRot);
  // Resolve from parents toward children. Every alignment reads updated
  // globals.
  std::vector<int> spineRoles{7};
  for (int role : {8, 54, 9, 10})
    if (p.roles[role] >= 0)
      spineRoles.push_back(role);
  for (size_t i = 1; i < spineRoles.size(); ++i)
    align(spineRoles[i - 1], spineRoles[i], up);
  for (int side = 0; side < 2; ++side) {
    Vec3 arm = left * (side ? -1.f : 1.f);
    int shoulder = 11 + side, upper = 13 + side, lower = 15 + side,
        hand = 17 + side;
    align(shoulder, upper, arm);
    align(upper, lower, arm);
    align(lower, hand, arm);
    // Aim the hand along its middle finger and keep the palm facing down.
    int index = 27 + side * 15, middle = 30 + side * 15,
        little = 36 + side * 15;
    align(hand, middle, arm);
    if (p.roles[index] >= 0 && p.roles[little] >= 0) {
      Vec3 width = position(index) - position(little);
      width = Norm(width - arm * Dot(width, arm));
      if (Len(width) > .9f) {
        float angle =
            std::atan2(Dot(arm, Cross(width, forward)), Dot(width, forward));
        int h = p.roles[hand];
        setWorld(h, Quat::AxisAngle(arm, angle) * p.bones[h].restRot);
      }
    }
    for (int finger = 0; finger < 4; ++finger) {
      int proximal = index + finger * 3;
      align(proximal, proximal + 1, arm);
      align(proximal + 1, proximal + 2, arm);
      int distal = p.roles[proximal + 2];
      if (distal >= 0) {
        // A terminal marker is useful for the last phalanx; never guess between
        // multiple children (some game rigs have corrective bones here).
        int child = -1, count = 0;
        for (size_t j = 0; j < p.bones.size(); ++j)
          if (p.bones[j].parent == distal) {
            child = int(j);
            ++count;
          }
        if (count == 1) {
          Vec3 from = p.bones[child].restPos - p.bones[distal].restPos;
          if (Len(from) > 1e-5f)
            setWorld(distal, Quat::FromTo(from, arm) * p.bones[distal].restRot);
        }
      }
    }
    // Preserve foot pitch and roll while straightening the legs; resetting a
    // foot to identity makes heels point sideways on rigs with Biped axes.
    int foot = p.roles[5 + side];
    Quat footWorld = p.bones[foot].restRot;
    align(1 + side, 3 + side, up * -1);
    align(3 + side, 5 + side, up * -1);
    setWorld(foot, footWorld);
    int toe = 19 + side;
    if (p.roles[toe] >= 0) {
      Vec3 v = position(toe) - position(5 + side);
      float vertical = Dot(v, up);
      Vec3 flat = v - up * vertical;
      if (Len(flat) > 1e-5f)
        align(5 + side, toe, forward * Len(flat) + up * vertical);
    }
  }
  profile = std::move(p);
  return true;
}
inline bool CalibrationTPoseValid(const RetargetProfile &p,
                                  Vec3 up = {0, 1, 0}) {
  if (!p.valid())
    return false;
  auto direction = [&](int a, int b) {
    return Norm(p.bones[p.roles[b]].restPos - p.bones[p.roles[a]].restPos);
  };
  up = Norm(up);
  Vec3 left = direction(14, 13);
  if (Dot(direction(0, 10), up) < .94f || std::fabs(Dot(left, up)) > .2f)
    return false;
  for (int side = 0; side < 2; ++side) {
    Vec3 arm = left * (side ? -1.f : 1.f);
    if (Dot(direction(13 + side, 15 + side), arm) < .94f ||
        Dot(direction(15 + side, 17 + side), arm) < .94f ||
        Dot(direction(1 + side, 3 + side), up * -1) < .94f ||
        Dot(direction(3 + side, 5 + side), up * -1) < .94f)
      return false;
  }
  return true;
}
struct SampledPose {
  std::vector<Quat> localRot, worldRot;
  std::vector<Vec3> worldPos;
  std::vector<Matrix> worldMatrix;
  std::vector<bool> write;
  std::array<bool,2> eyeDriven{}; // Authored local gaze, not inherited head motion or mirror cleanup.
  bool writeBone(size_t i,int role,const std::array<bool,2> &previousEyes) const {
    if(role==21||role==22)return eyeDriven[role-21]||previousEyes[role-21];
    return write[i];
  }
  Vec3 rootOffset;
  std::array<bool, 2> legIkActive{false, false};
  // 0: no adjustment, 1: applied, 2: unreachable endpoint clamped, -1: unmapped.
  std::array<int, 4> sizingStatus{};
};
inline bool TargetHierarchyTopological(const RetargetProfile &p) {
  for (size_t i = 0; i < p.bones.size(); ++i) {
    int par = p.bones[i].parent;
    if (par < -1 || par >= int(i))
      return false;
  }
  return true;
}
inline void BuildTargetBoneOrder(const RetargetProfile &p,
                                 std::vector<size_t> &order,
                                 std::vector<int> &safeParent) {
  const size_t n = p.bones.size();
  order.clear();
  order.reserve(n);
  safeParent.assign(n, -1);
  std::vector<uint8_t> state(n, 0);
  std::vector<size_t> chain;
  for (size_t start = 0; start < n; ++start) {
    if (state[start] == 2)
      continue;
    chain.clear();
    size_t cur = start;
    while (state[cur] == 0) {
      state[cur] = 1;
      chain.push_back(cur);
      int par = p.bones[cur].parent;
      if (par < 0 || size_t(par) >= n || state[size_t(par)] != 0)
        break;
      cur = size_t(par);
    }
    for (size_t k = chain.size(); k-- > 0;) {
      size_t idx = chain[k];
      int par = p.bones[idx].parent;
      if (par >= 0 && size_t(par) < n && state[size_t(par)] == 2)
        safeParent[idx] = par;
      state[idx] = 2;
      order.push_back(idx);
    }
  }
}
inline void RebuildPoseWorldImpl(const RetargetProfile &p, SampledPose &out,
                                 int root, bool topological,
                                 const std::vector<size_t> *cachedOrder = nullptr,
                                 const std::vector<int> *cachedParent = nullptr,
                                 std::vector<uint8_t> *scratchDirty = nullptr) {
  const size_t n = p.bones.size();
  if (!n || out.localRot.size() < n || out.worldRot.size() < n ||
      out.worldPos.size() < n || out.worldMatrix.size() < n)
    return;
  if (topological) {
    if (root < 0 || size_t(root) >= n) {
      for (size_t i = 0; i < n; ++i) {
        const auto &b = p.bones[i];
        auto local = TRS(b.localPos, out.localRot[i], b.localScale);
        if (b.parent < 0) {
          out.worldRot[i] = out.localRot[i];
          out.worldMatrix[i] = local;
        } else {
          out.worldRot[i] = NormQ(out.worldRot[b.parent] * out.localRot[i]);
          out.worldMatrix[i] = out.worldMatrix[b.parent] * local;
        }
        out.worldPos[i] = out.worldMatrix[i].position();
      }
      return;
    }
    uint8_t stackDirty[512];
    uint8_t *dirty = stackDirty;
    std::vector<uint8_t> localHeap;
    if (n <= sizeof(stackDirty)) {
      std::fill_n(stackDirty, n, uint8_t(0));
    } else if (scratchDirty) {
      scratchDirty->assign(n, 0);
      dirty = scratchDirty->data();
    } else {
      localHeap.assign(n, 0);
      dirty = localHeap.data();
    }
    dirty[root] = 1;
    for (size_t i = size_t(root); i < n; ++i) {
      const auto &b = p.bones[i];
      if (i != size_t(root)) {
        if (b.parent < 0 || !dirty[b.parent])
          continue;
        dirty[i] = 1;
      }
      auto local = TRS(b.localPos, out.localRot[i], b.localScale);
      if (b.parent < 0) {
        out.worldRot[i] = out.localRot[i];
        out.worldMatrix[i] = local;
      } else {
        out.worldRot[i] = NormQ(out.worldRot[b.parent] * out.localRot[i]);
        out.worldMatrix[i] = out.worldMatrix[b.parent] * local;
      }
      out.worldPos[i] = out.worldMatrix[i].position();
    }
    return;
  }
  std::vector<size_t> localOrder;
  std::vector<int> localParent;
  const std::vector<size_t> *ord = cachedOrder;
  const std::vector<int> *parMap = cachedParent;
  if (!ord || ord->size() != n || !parMap || parMap->size() != n) {
    BuildTargetBoneOrder(p, localOrder, localParent);
    ord = &localOrder;
    parMap = &localParent;
  }
  const bool full = root < 0 || size_t(root) >= n;
  std::vector<uint8_t> localDirty;
  uint8_t *dirty = nullptr;
  if (!full) {
    if (scratchDirty) {
      scratchDirty->assign(n, 0);
      dirty = scratchDirty->data();
    } else {
      localDirty.assign(n, 0);
      dirty = localDirty.data();
    }
    dirty[size_t(root)] = 1;
  }
  for (size_t idx : *ord) {
    int par = (*parMap)[idx];
    if (!full && idx != size_t(root)) {
      if (par < 0 || !dirty[size_t(par)])
        continue;
      dirty[idx] = 1;
    }
    const auto &b = p.bones[idx];
    auto local = TRS(b.localPos, out.localRot[idx], b.localScale);
    if (par < 0) {
      out.worldRot[idx] = out.localRot[idx];
      out.worldMatrix[idx] = local;
    } else {
      out.worldRot[idx] = NormQ(out.worldRot[par] * out.localRot[idx]);
      out.worldMatrix[idx] = out.worldMatrix[par] * local;
    }
    out.worldPos[idx] = out.worldMatrix[idx].position();
  }
}
inline void RebuildPoseWorldFrom(const RetargetProfile &p, SampledPose &out,
                                 int root) {
  RebuildPoseWorldImpl(p, out, root, TargetHierarchyTopological(p));
}
inline void RebuildPoseWorld(const RetargetProfile &p, SampledPose &out) {
  RebuildPoseWorldFrom(p, out, -1);
}
class Retargeter {
  const RigDefinition *source_ = nullptr;
  const MotionClip *clip_ = nullptr;
  const RetargetProfile *target_ = nullptr;
  RigEvaluator eval_;
  std::array<int, 55> sourceRole_;
  std::array<Quat, 55> alignedRest_;
  std::array<bool, 55> mirrorAffected_{}, affected_;
  std::array<std::array<bool,2>,2> eyeFk_{};
  std::vector<Quat> neutralLocal_;
  std::vector<ArmTwistBinding> armTwists_;
  std::array<bool,30> nativeFingers_{};
  std::array<Quat,30> fingerBasis_; // Source motion axes -> calibrated parent bind space.
  std::array<int, 2> legIkController_{-1, -1};
  std::vector<uint8_t> dirty_;
  std::vector<size_t> targetOrder_;
  std::vector<int> safeParent_;
  bool topological_ = true;
  Quat basis_;
  void prepareTargetHierarchy() {
    topological_ = TargetHierarchyTopological(*target_);
    if (!topological_) {
      BuildTargetBoneOrder(*target_, targetOrder_, safeParent_);
    } else {
      targetOrder_.clear();
      safeParent_.clear();
    }
  }
  int parentOf(size_t i) const {
    return topological_ ? target_->bones[i].parent : safeParent_[i];
  }
  void world() {
    RebuildPoseWorldImpl(*target_, output, -1, topological_, &targetOrder_,
                         &safeParent_, &dirty_);
  }
  void worldFrom(int root) {
    RebuildPoseWorldImpl(*target_, output, root, topological_, &targetOrder_,
                         &safeParent_, &dirty_);
  }
  void setWorld(int i, Quat q) {
    if (i < 0 || size_t(i) >= target_->bones.size())
      return;
    int p = parentOf(size_t(i));
    output.localRot[i] =
        NormQ((p >= 0 ? Conj(output.worldRot[p]) : Quat{}) * q);
    output.write[i] = true;
    worldFrom(i);
  }
  void applyMotionCalibration(const MotionCalibration &calibration) {
    output.sizingStatus.fill(0);
    if (!calibration.enabled) return;
    const size_t nBones = target_->bones.size();
    for (int limb = 0; limb < 4; ++limb) {
      const auto &s = calibration.limbs[limb];
      if (s.identity()) continue;
      int ar = (limb < 2 ? 13 : 1) + (limb & 1), br = ar + 2, cr = ar + 4;
      int a = target_->roles[ar], b = target_->roles[br], c = target_->roles[cr];
      auto descendant = [&](int child, int parent) {
        size_t steps = 0;
        for (int i = child; i >= 0 && size_t(i) < nBones && steps <= nBones;
             i = parentOf(size_t(i)), ++steps)
          if (i == parent) return true;
        return false;
      };
      if (a < 0 || size_t(a) >= nBones || b < 0 || size_t(b) >= nBones ||
          c < 0 || size_t(c) >= nBones || !output.write[a] || !output.write[b] ||
          !output.write[c] || !target_->bones[a].calibrated ||
          !target_->bones[b].calibrated || !target_->bones[c].calibrated ||
          !descendant(b, a) || !descendant(c, b)) {
        output.sizingStatus[limb] = -1;
        continue;
      }
      bool uniform = true;
      size_t scaleSteps = 0;
      for (int i = c; i >= 0 && size_t(i) < nBones && scaleSteps <= nBones;
           i = parentOf(size_t(i)), ++scaleSteps) {
        Vec3 scale = target_->bones[i].localScale;
        if (!std::isfinite(scale.x + scale.y + scale.z) || scale.x <= 0 ||
            std::fabs(scale.x - scale.y) > scale.x * .001f ||
            std::fabs(scale.x - scale.z) > scale.x * .001f) {uniform = false; break;}
      }
      if (!uniform) {output.sizingStatus[limb] = -1; continue;}
      Vec3 pa = output.worldPos[a], pb = output.worldPos[b], pc = output.worldPos[c];
      float upper = Len(pb - pa), lower = Len(pc - pb);
      if (upper < 1e-5f || lower < 1e-5f) {output.sizingStatus[limb] = -1; continue;}
      // An anatomical frame follows the torso/pelvis, independent of arbitrary
      // Biped local axes or the character's world heading.
      int root = target_->roles[0];
      int anchor = parentOf(size_t(a));
      Quat body = basis_;
      if (anchor >= 0)
        body = NormQ(output.worldRot[anchor] * Conj(target_->bones[anchor].restRot) * basis_);
      else if (root >= 0)
        body = NormQ(output.worldRot[root] * Conj(target_->bones[root].restRot) * basis_);
      // MMD model coordinates are left/up/back; expose forward-positive offsets.
      LimbCalibration local = s; local.offset.z *= -1;
      Vec3 goal = CalibratedLimbGoal(pa, pb, pc, body, local);
      Vec3 axis = Norm(pc - pa), bend = pb - pa;
      bend = bend - axis * Dot(bend, axis);
      if (Len(bend) < (upper + lower) * 1e-4f) {
        // Straight limbs have no bend plane. Pick an anatomical plane, not a
        // world-space axis, so turning the actor cannot flip knees or elbows.
        bend = body * Vec3{0, 0, limb < 2 ? 1.f : -1.f};
        bend = bend - axis * Dot(bend, axis);
        if (Len(bend) < 1e-5f) bend = body * Vec3{(limb & 1) ? -1.f : 1.f, 0, 0};
      }
      Vec3 pole = pa + Norm(bend) * (upper + lower);
      Quat endRotation = output.worldRot[c];
      Vec3 solvedA = pa, solvedB = pb, solvedC = pc;
      SolveTwoBone(solvedA, solvedB, solvedC, goal, pole, true);
      output.sizingStatus[limb] = Len(solvedC - goal) > 2e-4f ? 2 : 1;
      setWorld(a, NormQ(Quat::FromTo(pb - pa, solvedB - pa) * output.worldRot[a]));
      setWorld(b, NormQ(Quat::FromTo(output.worldPos[c] - output.worldPos[b],
                                   solvedC - solvedB) * output.worldRot[b]));
      setWorld(c, endRotation);
    }
  }
  void applyAmplitude(const MotionAmplitude &amplitude, const MotionCalibration &calibration) {
    bool changed = false;
    const MotionAmplitude originalAmplitude;
    const auto &effectiveAmplitude = calibration.enabled ? amplitude : originalAmplitude;
    for (size_t i = 0; i < target_->bones.size(); ++i) {
      const int role = target_->bones[i].role;
      const float factor = calibration.factor(role) * effectiveAmplitude.factor(role);
      if (output.write[i] && factor != 1) {
        output.localRot[i] = ScaleMotionRotation(neutralLocal_[i], output.localRot[i], factor);
        changed = true;
      }
      const Vec3 offset = calibration.offset(role);
      if (output.write[i] && (offset.x != 0 || offset.y != 0 || offset.z != 0)) {
        // Reapply a constant local angular offset to this fresh sample after
        // IK and amplitude. Never feed the corrected previous frame back in.
        output.localRot[i] = NormQ(output.localRot[i] * Quat::FromEulerDeg(offset));
        changed = true;
      }
    }
    // Helpers use the same sampled time and amplitude as the mapped limb.
    // Their side-branch rotations cannot move the elbow, hand or fingers.
    changed=ApplyArmTwists(armTwists_,eval_.pose,*target_,effectiveAmplitude,output,calibration)||changed;
    if (changed) world();
  }

public:
  // Already-retargeted Blender bones still use the player's sizing and joint
  // correction stage. Never retarget them a second time through an MMD rig.
  void sampleNative(const RetargetProfile &profile, const std::vector<Quat> &rotations,
                    const std::vector<bool> &writes, Vec3 root, Quat bodyBasis,
                    const MotionAmplitude &amplitude, const MotionCalibration &calibration) {
    target_=&profile;basis_=bodyBasis;armTwists_.clear();
    prepareTargetHierarchy();
    neutralLocal_.clear();for(const auto &b:profile.bones)neutralLocal_.push_back(b.localRot);
    output.localRot=rotations;output.write=writes;
    for(int e=0;e<2;++e)output.eyeDriven[e]=profile.roles[21+e]>=0&&writes[profile.roles[21+e]];
    output.worldRot.resize(profile.bones.size());output.worldPos.resize(profile.bones.size());
    output.worldMatrix.resize(profile.bones.size());output.legIkActive={false,false};
    output.rootOffset=CalibratedTravel(root,calibration);
    world();applyMotionCalibration(calibration);applyAmplitude(amplitude,calibration);
  }
  SampledPose output;
  float suggestedScale = .08f;
  Quat sourceBasis() const { return basis_; }
  const RigPose &sourcePose() const { return eval_.pose; }
  bool drivesEye(int side,bool mirror) const { return (mirror?mirrorAffected_:affected_)[21+side]; }
  const std::vector<std::string> &unmapped() const { return eval_.unmapped; }
  size_t armTwistChannels() const { return armTwists_.size(); }
  size_t nativeFingerCount() const { return std::count(nativeFingers_.begin(),nativeFingers_.end(),true); }
  std::array<int,2> armTwistRoles(int index) const {
    for(const auto &b:armTwists_)for(int helper:b.helpers)
      if(helper==index)return {b.endRole-2,b.endRole};
    return {-1,-1};
  }
  void bind(const RigDefinition &source, const MotionClip &clip,
            const RetargetProfile &target,
            const std::map<int, std::string> &roleBindings = {},
            const std::map<std::string, std::string> &trackBindings = {}) {
    source_ = &source;
    clip_ = &clip;
    target_ = &target;
    prepareTargetHierarchy();
    sourceRole_.fill(-1);
    affected_.fill(false);mirrorAffected_.fill(false);
    eyeFk_={};
    bool bodyMotion = false;
    for (const auto &track : clip.bones)
      bodyMotion = bodyMotion || !EyeBone(track.first);
    sourceRole_ = DefaultSourceRoles(source);
    auto geometryRoles = sourceRole_;
    for (const auto &kv : roleBindings) {
      if (kv.first < 0 || kv.first >= 55)
        throw std::runtime_error("Invalid retarget role");
      int i = kv.second.empty() ? -1 : source.find(kv.second);
      if (!kv.second.empty() && i < 0)
        throw std::runtime_error("Mapped source bone does not exist: " + kv.second);
      sourceRole_[kv.first] = i;
      if (i >= 0) geometryRoles[kv.first] = i;
    }
    eval_.bind(source, clip, trackBindings, std::vector<int>(sourceRole_.begin(), sourceRole_.end()));
    legIkController_ = {source.find(u8"左足IK"), source.find(u8"右足IK")};
    armTwists_=BindArmTwists(source,sourceRole_,target);
    auto sp = [&](int r) {
      int i = geometryRoles[r];
      return (i >= 0 && size_t(i) < source.bones.size()) ? source.bones[i].rest : Vec3{};
    };
    auto tp = [&](int r) {
      int i = target.roles[r];
      return (i >= 0 && size_t(i) < target.bones.size()) ? target.bones[i].restPos : Vec3{};
    };
    const Quat sourceBody=BodyBasis(sp(13), sp(14), sp(0), sp(10));
    basis_ = NormQ(BodyBasis(tp(13), tp(14), tp(0), tp(10)) * Conj(sourceBody));
    nativeFingers_.fill(false);
    auto descendant = [](const auto &bones, int child, int ancestor) {
      if(child==ancestor)return false;
      size_t steps = 0;
      while (child >= 0 && size_t(child) < bones.size() && child != ancestor && steps <= bones.size()) {
        child = bones[child].parent;
        ++steps;
      }
      return child == ancestor;
    };
    auto targetDescendant = [&](int child, int ancestor) {
      if (child == ancestor) return false;
      size_t steps = 0;
      while (child >= 0 && size_t(child) < target.bones.size() &&
             child != ancestor && steps <= target.bones.size()) {
        child = parentOf(size_t(child));
        ++steps;
      }
      return child == ancestor;
    };
    for(int side=0;side<2;++side) {
      const int hand=17+side;
      if(sourceRole_[hand]<0||target.roles[hand]<0||size_t(target.roles[hand])>=target.bones.size()||
         !target.bones[target.roles[hand]].calibrated)continue;
      // Thumb rotations are authored relative to the source hand's rest
      // orientation. Body axes alone can turn a closing Finger0 key into
      // abduction when the source and target palms differ (e.g. A vs T pose).
      // Transport the axes once through the two rest palms; keep the chosen
      // native/PMX neutral and the full authored angle, including thumb roll.
      Quat thumbBasis=basis_,sourcePalm,targetPalm;
      const int index=27+side*15;
      bool palm=true;
      for(int role:{index,index+3,index+9}) {
        const int si=geometryRoles[role],ti=target.roles[role];
        palm=palm&&si>=0&&ti>=0&&size_t(ti)<target.bones.size()&&target.bones[ti].calibrated&&
            descendant(source.bones,si,sourceRole_[hand])&&
            targetDescendant(ti,target.roles[hand]);
      }
      if(palm&&PalmBasis(sp(hand),sp(index+3),sp(index),sp(index+9),sourcePalm)&&
          PalmBasis(tp(hand),tp(index+3),tp(index),tp(index+9),targetPalm)) {
        // With a character PMX neutral, the default source must also use that
        // PMX's rest hand axes. A generic A-pose palm plus PMX thumb directions
        // is a hybrid rig: even correctly transported keys then bend wrongly.
        // Explicit source PMX / T pose / remapped hand roles take precedence.
        bool characterSource=source.builtin&&source.builtinPreset==BuiltinRigPreset::StandardMmd&&
            target.thumbSourcePalmValid[side];
        for(int role:{hand,index,index+3,index+9,24+side*15,25+side*15,26+side*15})
          characterSource=characterSource&&roleBindings.find(role)==roleBindings.end();
        if(characterSource)sourcePalm=target.thumbSourcePalm[side];
        thumbBasis=NormQ(targetPalm*Conj(sourcePalm));
      }
      // Each finger is independent: a missing pinky joint must not disable a
      // valid thumb, and a legacy two-joint thumb must not invent a third key.
      for(int finger=0;finger<5;++finger) {
        const int first=24+side*15+finger*3;bool chain=true;
        for(int joint=0;joint<3;++joint) {
          const int role=first+joint,parent=joint?role-1:hand;
          const int si=sourceRole_[role],ti=target.roles[role];
          chain=chain&&si>=0&&ti>=0&&size_t(ti)<target.bones.size()&&target.bones[ti].calibrated&&
              descendant(source.bones,si,sourceRole_[parent])&&
              targetDescendant(ti,target.roles[parent]);
          nativeFingers_[role-24]=chain;
          if(chain)fingerBasis_[role-24]=NormQ(Conj(target.bones[target.roles[parent]].restRot)*
              (finger==0?thumbBasis:basis_));
        }
      }
    }
    float sl=0,tl=0;
    for(int side=0;side<2;++side) {
      sl+=Len(sp(1+side)-sp(3+side))+Len(sp(3+side)-sp(5+side));
      tl+=Len(tp(1+side)-tp(3+side))+Len(tp(3+side)-tp(5+side));
    }
    suggestedScale=sl>1e-5f&&tl>1e-5f?Clamp(tl/sl,.001f,.3f):.08f;
    const int child[55] = {7,  3,  4,  5,  6,  19, 20, 8,  54, 10, -1,
                           13, 14, 15, 16, 17, 18, 30, 45, -1, -1, -1,
                           -1, -1, 25, 26, -1, 28, 29, -1, 31, 32, -1,
                           34, 35, -1, 37, 38, -1, 40, 41, -1, 43, 44,
                           -1, 46, 47, -1, 49, 50, -1, 52, 53, -1, 9};
    // Parents at/above the head move the eyes in world space, not in their sockets.
    std::set<int> headChain;
    for(int role : {10,9,8,7,0})
      for(int i=sourceRole_[role];i>=0&&size_t(i)<source.bones.size()&&headChain.insert(i).second;i=source.bones[i].parent) {}
    for (int r = 0; r < 55; r++) {
      int si = sourceRole_[r], ti = target.roles[r];
      if (si < 0 || size_t(si) >= source.bones.size() ||
          ti < 0 || size_t(ti) >= target.bones.size())
        continue;
      Quat rest = target.bones[ti].restRot;
      int cr = child[r];
      // An ankle-to-toe vector describes the shoe's pivot geometry, not its
      // sole orientation. Aiming it at the source vector adds a constant tilt
      // even for neutral motion (different heels/toe heights). Transfer the
      // source foot rotation onto the calibrated game foot frame instead.
      const bool foot = r == 5 || r == 6;
      const int side=r>=39?1:0,hand=17+side;
      const bool nativeFinger=r>=24&&r<=53&&nativeFingers_[r-24];
      // Keep the target's calibrated finger zero pose, including an optional
      // character-specific thumb reference applied to the playback copy.
      // A/T or motion-source PMX geometry must not replace that calibration.
      if(nativeFinger)
        rest=NormQ(alignedRest_[hand]*Conj(target.bones[target.roles[hand]].restRot)*rest);
      if (!nativeFinger && !foot && cr >= 0 && sourceRole_[cr] >= 0 && target.roles[cr] >= 0) {
        Vec3 a = tp(cr) - tp(r), b = basis_ * (sp(cr) - sp(r));
        if (Len(a) > 1e-5f && Len(b) > 1e-5f)
          rest = NormQ(Quat::FromTo(a, b) * rest);
      }
      // A finger's last phalanx has no next mapped joint to aim at. Keeping
      // its unaligned world rest frame cancels its parent's A/T correction,
      // creating an artificial backward bend (about 45 degrees for A-pose).
      // Carry the previous phalanx's REST correction through the real chain;
      // the sampled distal rotation is still applied independently below.
      bool terminalFinger = !nativeFinger && r >= 24 && r <= 53 && (r - 24) % 3 != 0 &&
          (cr < 0 || sourceRole_[cr] < 0 || target.roles[cr] < 0);
      if (terminalFinger && sourceRole_[r - 1] >= 0 && target.roles[r - 1] >= 0) {
        int sourceParent = source.bones[si].parent;
        size_t sourceSteps = 0;
        while (sourceParent >= 0 && size_t(sourceParent) < source.bones.size() &&
               sourceParent != sourceRole_[r - 1] && sourceSteps <= source.bones.size()) {
          sourceParent = source.bones[sourceParent].parent;
          ++sourceSteps;
        }
        if (sourceParent != sourceRole_[r - 1])
          sourceParent = -1;
        int targetParent = parentOf(size_t(ti));
        size_t targetSteps = 0;
        while (targetParent >= 0 && size_t(targetParent) < target.bones.size() &&
               targetParent != target.roles[r - 1] && targetSteps <= target.bones.size()) {
          targetParent = parentOf(size_t(targetParent));
          ++targetSteps;
        }
        if (targetParent != target.roles[r - 1])
          targetParent = -1;
        // Explicit mappings can point at unrelated bones. Do not treat such
        // mappings as an anatomical finger chain or guess from child names.
        if (sourceParent >= 0 && targetParent >= 0)
          rest = NormQ(alignedRest_[r - 1] *
                       Conj(target.bones[targetParent].restRot) * rest);
      }
      alignedRest_[r] = rest;
      for(bool mirror:{false,true}) {
      if(r==21||r==22) {
        bool fk=false;
        std::set<int> seenEye;
        for(int i=si;i>=0&&size_t(i)<source.bones.size()&&(i==si||!headChain.count(i))&&seenEye.insert(i).second;i=source.bones[i].parent) {
          const auto &b=source.bones[i];
          if(eval_.hasTrack(i,mirror))fk=true;
          for(const auto &d:b.drivers)if(eval_.hasTrack(d.source,mirror))fk=true;
          // PMX rotational grants consume local/append rotations, never the
          // grant source's entire world-space parent chain.
          size_t grantSteps=0;
          for(const RigBone *g=&b;g->grant>=0&&size_t(g->grant)<source.bones.size()&&g->grantRotation&&g->grantWeight!=0&&grantSteps<=source.bones.size();++grantSteps) {
            const auto &parent=source.bones[g->grant];
            if(g->grantLocal||parent.grant<0) {fk|=eval_.hasTrack(g->grant,mirror);break;}
            g=&parent;
          }
        }
        eyeFk_[mirror][r-21]=fk;
        bool aim=false;
        for(const auto &a:source.aims)if(a.bone==si&&eval_.controlTracked(a.source,mirror))aim=true;
        (mirror?mirrorAffected_:affected_)[r]=fk||aim;
        continue;
      }
      std::set<int> seen;
      std::function<bool(int)> affects = [&](int i) {
        if (i < 0 || size_t(i) >= source.bones.size() || !seen.insert(i).second)
          return false;
        auto &b = source.bones[i];
        if(eval_.hasTrack(i,mirror)||affects(b.parent)||affects(b.grant))return true;
        for(const auto &d:b.drivers)if(eval_.hasTrack(d.source,mirror))return true;
        for(const auto &a:source.aims)if(a.bone==i&&affects(a.source))return true;
        return false;
      };
      // VMD omits neutral bones. A body clip still needs a coherent neutral
      // parent chain, including links driven exclusively by IK controllers.
      (mirror?mirrorAffected_:affected_)[r] =
          affects(si) || (bodyMotion && r != 21 && r != 22 && r != 23);
      }
    }
    output.localRot.resize(target.bones.size());
    output.worldRot.resize(target.bones.size());
    output.worldPos.resize(target.bones.size());
    output.worldMatrix.resize(target.bones.size());
    output.write.resize(target.bones.size());
    // Use the aligned source rest pose, not arbitrary game idle/calibration
    // rotations. Convert to local space through the real parent hierarchy.
    neutralLocal_.resize(target.bones.size());
    for (size_t step = 0; step < target.bones.size(); ++step) {
      const size_t i = topological_ ? step : targetOrder_[step];
      const auto &b = target.bones[i];
      const int par = parentOf(i);
      Quat parent = par >= 0 ? output.worldRot[par] : Quat{};
      bool mapped = b.role >= 0 && b.role < 55 &&
                    sourceRole_[b.role] >= 0 && affected_[b.role];
      Quat rest = mapped ? alignedRest_[b.role] : NormQ(parent * b.localRot);
      neutralLocal_[i] = mapped ? NormQ(Conj(parent) * rest) : b.localRot;
      output.worldRot[i] = rest;
    }
  }
  void sample(double frame, float scale, bool inPlace, float height,
              IkMode mode = IkMode::FollowMotion,
              const MotionAmplitude &amplitude = {},
              const MotionCalibration &calibration = {},bool mirror=false) {
    eval_.sample(frame, mode,mirror);
    const auto &affected=mirror?mirrorAffected_:affected_;
    for(int e=0;e<2;++e)output.eyeDriven[e]=target_->roles[21+e]>=0&&
        (eyeFk_[mirror][e]||eval_.aimed(sourceRole_[21+e]));
    output.legIkActive = {false, false};
    output.rootOffset = {};
    output.sizingStatus.fill(0);
    int hip = sourceRole_[0];
    if (hip >= 0 && affected[0])
      output.rootOffset =
          basis_ * CalibratedTravel(eval_.pose.positions[hip] - source_->bones[hip].rest, calibration) *
          scale;
    if (inPlace) {
      output.rootOffset.x = 0;
      output.rootOffset.z = 0;
    }
    output.rootOffset.y += height;
    for (size_t step = 0; step < target_->bones.size(); step++) {
      const size_t i = topological_ ? step : targetOrder_[step];
      auto &b = target_->bones[i];
      const int par = parentOf(i);
      output.localRot[i] = b.localRot;
      output.write[i] = false;
      int r = b.role;
      if (r >= 0 && sourceRole_[r] >= 0 &&
          ((r==21||r==22)?output.eyeDriven[r-21]:affected[r])) {
        Quat desired = NormQ(basis_ * eval_.pose.rotations[sourceRole_[r]] *
                             Conj(basis_) * alignedRest_[r]);
        const int side=r>=39?1:0,hand=17+side;
        if (r>=24&&r<=53&&nativeFingers_[r-24]) {
          // Follow EIEM's native-parent bind-delta convention (ghost_rig.h,
          // DirectVmdEvaluateLocalPose / DirectVmdRetargetLocalRotation,
          // 1bc9baa, AGPL-3.0). Each joint uses its own calibrated parent frame;
          // thumb axes additionally account for the source/target rest palms.
          // Remove the inherited source parent rotation before applying its
          // independent key, so Finger0 is not applied again at Finger01/02.
          const int parentRole=(r-24)%3?r-1:hand;
          const Quat relative=NormQ(Conj(eval_.pose.rotations[sourceRole_[parentRole]])*
              eval_.pose.rotations[sourceRole_[r]]);
          const Quat basis=fingerBasis_[r-24];
          const int parentBone=target_->roles[parentRole];
          desired=NormQ(output.worldRot[parentBone]*basis*relative*Conj(basis)*
              Conj(target_->bones[parentBone].restRot)*b.restRot);
        }
        Quat parent = par >= 0 ? output.worldRot[par] : Quat{};
        output.localRot[i] = NormQ(Conj(parent) * desired);
        output.write[i] = true;
      }
      output.worldRot[i] =
          par >= 0 ? NormQ(output.worldRot[par] * output.localRot[i])
                   : output.localRot[i];
      output.worldMatrix[i] =
          (par >= 0 ? output.worldMatrix[par] : Matrix{}) *
          TRS(b.localPos, output.localRot[i], b.localScale);
      output.worldPos[i] = output.worldMatrix[i].position();
    }
    if (hip < 0) {
      applyAmplitude(amplitude, calibration);
      return;
    }
    for (int side = 0; side < 2; side++) {
      int ar = side ? 2 : 1, br = side ? 4 : 3, cr = side ? 6 : 5;
      int a = target_->roles[ar], b = target_->roles[br],
          c = target_->roles[cr], sc = sourceRole_[cr], sb = sourceRole_[br],
          saIndex = sourceRole_[ar];
      if (a < 0 || b < 0 || c < 0 || sc < 0 || sb < 0 || saIndex < 0 ||
          !affected[ar] ||
          !eval_.ikEnabled(legIkController_[side], frame, mode))
        continue;
      Vec3 pa = output.worldPos[a], pb = output.worldPos[b],
           pc = output.worldPos[c];
      Vec3 sourceUpper = eval_.pose.positions[sb] - eval_.pose.positions[saIndex];
      Vec3 sourceLower = eval_.pose.positions[sc] - eval_.pose.positions[sb];
      Vec3 sourceReach = sourceUpper + sourceLower;
      float upperLength = Len(pb - pa), lowerLength = Len(pc - pb);
      if (upperLength < 1e-5f || lowerLength < 1e-5f ||
          Len(sourceUpper) < 1e-5f || Len(sourceLower) < 1e-5f || Len(sourceReach) < 1e-5f)
        continue;
      // Transfer the source knee angle and hip-to-ankle direction onto the
      // target's actual thigh/shin lengths. Scaling the whole pelvis-to-foot
      // vector by root-motion units made targets unreachable and erased bends.
      float bendCos = Clamp(Dot(Norm(sourceUpper), Norm(sourceLower)), -1, 1);
      float reach = std::sqrt((std::max)(0.f, upperLength * upperLength +
          lowerLength * lowerLength + 2 * upperLength * lowerLength * bendCos));
      Vec3 goal = pa + (basis_ * Norm(sourceReach)) * reach;
      Vec3 pole = pa + (basis_ * Norm(sourceUpper)) * (upperLength + lowerLength);
      output.legIkActive[side] = true;
      Quat foot = output.worldRot[c];
      Vec3 sa = pa, sbpos = pb, scpos = pc;
      SolveTwoBone(sa, sbpos, scpos, goal, pole, true);
      setWorld(a,
               NormQ(Quat::FromTo(pb - pa, sbpos - sa) * output.worldRot[a]));
      setWorld(b, NormQ(Quat::FromTo(output.worldPos[c] - output.worldPos[b],
                                     scpos - sbpos) *
                        output.worldRot[b]));
      setWorld(c, foot);
    }
    applyMotionCalibration(calibration);
    applyAmplitude(amplitude, calibration);
  }
};
} // namespace mmd

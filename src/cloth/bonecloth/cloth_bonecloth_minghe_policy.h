#pragma once
// Minghe PMX 0d9c32aecb96: upper five rows use 0.1 PMX-unit box
// half-thickness, middle rows 0.3, lower rows up to 1.0. Matching coat
// landmarks give 0.08 game units / PMX unit. BBC has one depth curve,
// so use the maximum thickness within each row, retaining lower coverage.
inline float MingheCoatContactRadius(float depth) {
  constexpr float rows[]{.008f,.008f,.008f,.008f,.008f,.024f,.024f,.024f,.024f,.08f,.08f,.08f,.08f,.08f,.08f};
  const float x=std::clamp(depth,0.f,1.f)*14.f;const int n=(std::min)(13,int(x));
  return rows[n]+(rows[n+1]-rows[n])*(x-n);
}
// This waist capsule is shared with ribbon and hair teams. Replace just
// the skirt slot, using the same private lifetime as supplementary calves.
constexpr size_t ClothMingheWaistSlot=5;
static bool ClothMingheWaistSource(const ClothBoneProfile &p) {
  if(!eiem_cloth_asset::SourceMingheCoatSelection(p)||
      !eiem_cloth_asset::SourceRevisionMatches(eiem_cloth_asset::MingheSkirtRevisions,p.prefabSha,p.signature)||
      !p.colliders||p.colliderCount!=13)return false;
  const auto &asset=p.colliders[ClothMingheWaistSlot];
  return asset.name&&asset.parent&&!asset.parentIsAnimator&&
      !strcmp(asset.name,"Magica Capsule Collider (Bip001_Spine)")&&!strcmp(asset.parent,"Bip001_Spine");
}
static bool ClothMingheWaistSize(const CollisionGeometry &g,Vector3 &size) {
  if(!g.valid||!g.active||!g.enabled||!g.uniform||!g.flagsKnown||g.reverse||!g.centered||g.separated||
      strcmp(g.type,"BeyondBoneCapsuleCollider")||strcmp(g.direction,"X")||
      !SurfaceVisibleSame(g.center,Vector3{.03f,0,0})||!SurfaceVisibleSame(g.size,Vector3{.136f,.143f,.351f}))return false;
  // Total length includes both caps. Preserve the two sphere centers.
  size={g.size.x-.01f,g.size.y,g.size.z-.02f};
  return true;
}
static bool ClothMingheWaistPrepare(ClothBoneRuntime &s,std::vector<void*> &colliders) {
  if(!ClothMingheWaistSource(*s.profile))return true;
  if(!ClothOnMainThread()||!s_clothSurfaceAtBoundary||s_clothInputUpdateDepth!=1||!ClothOwns(s.owner)||
      s.stopRequested||s.colliders.size()!=13||colliders.size()!=12||!s.calfColliders.empty())return false;
  auto source=ClothTarget(s.colliders[ClothMingheWaistSlot]);if(!source)return false;
  const auto before=CollisionReadGeometry(source);Vector3 size{};
  if(!ClothMingheWaistSize(before,size)||!ClothCalfCreate(s.calfColliders,nullptr,nullptr,source,&size))return false;
  auto copy=ClothTarget(s.calfColliders.back().collider);if(!copy||copy==source)return false;
  const auto after=CollisionReadGeometry(copy);
  if(!after.valid||!after.flagsKnown||after.separated||!after.centered||after.reverse||
      strcmp(after.direction,"X")||!SurfaceVisibleSame(after.size,size)||
      !SurfaceVisibleSame(after.center,before.center)||
      eiem_collision::Length(after.world.a-before.world.a)>.0001||
      eiem_collision::Length(after.world.b-before.world.b)>.0001)return false;
  colliders.insert(colliders.begin()+ClothMingheWaistSlot,copy);
  Log("[CLOTH-MINGHE] stage=private-waist-prepared radius=%g originalRadius=%g axisUnchanged=1 sourceUntouched=1 registration=pending",size.x,before.size.x);
  return true;
}

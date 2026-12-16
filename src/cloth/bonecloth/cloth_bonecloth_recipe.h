#pragma once
#include <cstdint>
#include <cmath>
#include "cloth_bonecloth_coat_source.h"
#include "cloth_bonecloth_profile.h"
#include "cloth_bonecloth_short_policy.h"
#include "cloth_bonecloth_strip_width_policy.h"
#include "cloth_bonecloth_sleeve_reference.h"
#include "../core/cloth_skin_guard.h"
#include "../collision/cloth_response_frame.h"
struct ClothBoneLocalMeshConfig {
  const char *renderer,*signature,*bundleName,*asset;
  unsigned resource,bytes;uint64_t hash;
  int sourceBones,skinVertices;const float (*bindings)[16];
  int bindingCount;const int *bindingNativeIndices;
  int sourceVertices=0,candidateVertices=0,candidateIndices=0;
  uint64_t candidateIndexHash=0;
  const char *parent=nullptr;
  const eiem_cloth_skin::Sample *samples=nullptr;size_t sampleCount=0;
  const eiem_cloth_skin::Edge *edges=nullptr;size_t edgeCount=0;
  const eiem_cloth_skin::Seam *seams=nullptr;size_t seamCount=0;
  const int *foreignBindings=nullptr;int foreignCount=0;
  const unsigned char *generatedBytes=nullptr;
  const std::array<uint16_t,4> *generatedWeights=nullptr;
  const std::array<uint8_t,4> *generatedIndices=nullptr;
  size_t generatedVertexCount=0;
  const std::array<float,4> *generatedFloatWeights=nullptr;
};
inline bool ClothGeneratedSkinMatches(const float *weights,const int *indices,const std::array<uint16_t,4> &expected,const std::array<uint8_t,4> &bones) {
  unsigned sum=0;for(auto q:expected)sum+=q;if(!sum||sum>65536)return false;
  bool raw=true,normalized=true;std::array<double,4> actual{};
  for(int k=0;k<4;++k){if(!std::isfinite(weights[k])||weights[k]<0)return false;if(weights[k]==0)continue;int found=-1;
    for(int j=0;j<4;++j)if(expected[j]&&indices[k]==bones[j]){found=j;break;}if(found<0)return false;actual[found]+=weights[k];}
  for(int k=0;k<4;++k)if(expected[k]){if(actual[k]<=0)return false;
    raw&=std::abs(actual[k]-double(expected[k])/65535)<2e-6;normalized&=std::abs(actual[k]-double(expected[k])/sum)<2e-6;}
  return raw||normalized;
}
inline bool ClothGeneratedSkinMatches(const float *weights,const int *indices,const std::array<float,4> &expected,const std::array<uint8_t,4> &bones) {
  double sum=0;for(float w:expected){if(!std::isfinite(w)||w<0)return false;sum+=w;}if(std::abs(sum-1)>.0001)return false;
  bool raw=true,normalized=true;std::array<double,4> actual{};
  for(int k=0;k<4;++k){if(!std::isfinite(weights[k])||weights[k]<0)return false;if(weights[k]==0)continue;int found=-1;
    for(int j=0;j<4;++j)if(expected[j]>0&&indices[k]==bones[j]){found=j;break;}if(found<0)return false;actual[found]+=weights[k];}
  for(int k=0;k<4;++k)if(expected[k]>0){if(actual[k]<=0)return false;raw&=std::abs(actual[k]-expected[k])<2e-6;normalized&=std::abs(actual[k]-expected[k]/sum)<2e-6;}
  return raw||normalized;
}
struct ClothBoneBodySphere {int bone;Vector3 center;float radius;float endRadius=0,length=0;
  Quaternion rotation{0,0,0,1};
  // Some render palettes contain a limb twist but omit its animated parent.
  // Use that verified direct-parent frame for contacts, never the twist output.
  bool parentFrame=false;
  bool Capsule() const {return length>0;}
};
// One publisher owns the private mesh; bounded suppliers retain their native teams.
constexpr int ClothSharedSkinBase=1024,ClothSharedSkinMaxRefs=128;
struct ClothBoneSharedBinding {const char *component=nullptr;int bone=-1;};
struct ClothBoneResponseFrame {
  eiem_cloth_response::Frame frame{};
  Vector3 center{},size{};
  bool reverse=false,separated=false,centered=false;
};
struct ClothBoneResponsePoint {const char *name=nullptr,*parent=nullptr;int attribute=0;};
struct ClothBoneResponseFace {std::array<int,3> ids{};int outside=0;};
constexpr float ClothLongPanelDistanceStiffness=.3f,ClothLongPanelTetherStretch=1.f;
constexpr int ClothLongPanelColumns=20,ClothLongPanelRows=11;
constexpr int ClothLongPanelParticles=ClothLongPanelColumns*ClothLongPanelRows;
constexpr int ClothLongPanelIdentities=40+ClothLongPanelParticles;
constexpr int ClothLongPanelFaces=2*ClothLongPanelColumns*(ClothLongPanelRows-1);
static_assert(ClothLongPanelParticles<=ClothBoneMaxParticles&&ClothLongPanelIdentities<=ClothBoneMaxIdentities);
struct ClothBoneLocalRecipe {
  const char *signature=nullptr,*baseSignature=nullptr,*prefabSha=nullptr;
  bool loop=true,bodyCoverage=false,multipleLod=false,rootSkinTransition=false;
  const char *contactProducer=nullptr;
  const int *contactOmissions=nullptr;int contactOmissionCount=0;
  int originalCount=0,originalRoots=0,depth=0,addedCount=0,rootCount=0;
  const ClothBoneAsset *added=nullptr;
  const int *columns=nullptr,*roots=nullptr,*parents=nullptr;
  const float *radii=nullptr,*radiusCurve=nullptr;
  const std::array<int,2> *cross=nullptr;int crossCount=0;
  const ClothBoneLocalMeshConfig *meshes=nullptr;int meshCount=0;
  const ClothBoneNativeGraph *graphs=nullptr;int graphCount=0;
  float distanceStiffness=1.0f,tetherStretch=0,bendingStiffness=-1;
  float rootRotation=-1;
  const float *distanceCurve=nullptr;
  bool runtimeGenerated=false;
  const char *sharedSkinGroup=nullptr,*sharedPublisher=nullptr;
  const ClothBoneSharedBinding *sharedBindings=nullptr;int sharedBindingCount=0;
  bool sharedSkinSupplier=false,sourceSleeve=false;
  bool SharedSkin() const {return runtimeGenerated&&sharedSkinGroup&&sharedPublisher&&
      sharedBindingCount>=0&&sharedBindingCount<=ClothSharedSkinMaxRefs&&
      (!sharedBindingCount||sharedBindings);}
  bool SharedSupplier() const {return SharedSkin()&&sharedSkinSupplier&&sourceSleeve&&meshCount==0&&
      originalCount==ClothSleeveSourceCount&&originalRoots==1&&depth==7&&addedCount==ClothSleeveParticles&&rootCount==1&&
      !loop&&multipleLod&&!crossCount&&graphCount==1&&graphs&&graphs[0].faceCount==0&&
      graphs[0].lineCount==ClothSleeveLinks&&bodyCoverage&&bodyAsset&&bodySphereCount==9;}
  bool ribbonSurface=false;
  int separatedPanels=0;
  bool separatedWidth=false;
  bool partialSurface=false;
  size_t preservedVertices=0;
  bool sourcePanelFit=false;
  bool resampledPanel=false;
  bool ReplacesSourceParticles() const {return resampledPanel||SharedSupplier();}
  const ClothBoneRendererAsset *bodyAsset=nullptr;
  const ClothBoneBodySphere *bodySpheres=nullptr;int bodySphereCount=0;
  bool sourceApronFit=false;
  bool sourceCoatWaist=false;
  bool sourceBodyOnly=false;
  bool sourceShortSkin=false;
  bool sourceShortSides=false;
  bool sourceCoatLegs=false;
  bool sourceForkCoat=false;
  int nativeLayer=0;
  const char *layerPeer=nullptr;
  const ClothBoneResponseFace *layerFaces=nullptr;int layerFaceCount=0;
  float layerContactScale=0,layerContactRequired=0;
  size_t layerContactSamples=0;bool layerContactCapped=false;
  float layerContactClearanceLimit=0,layerContactClearanceGap=0;
  size_t layerContactClearanceChecks=0,layerContactPreloaded=0;int layerContactClearanceKind=0;
  bool CoatWaistSkinOnly() const {return sourceCoatWaist&&runtimeGenerated&&!loop&&multipleLod&&
      originalCount==24&&originalRoots==6&&depth==4&&addedCount==0&&rootCount==6&&
      meshCount>0&&meshCount<=16&&crossCount==0&&graphs&&graphCount==2&&
      !bodyCoverage&&!bodyAsset&&!bodySphereCount&&!nativeLayer&&!contactProducer&&
      !sourcePanelFit&&!sourceApronFit&&!sourceShortSkin&&!sourceShortSides&&!resampledPanel&&
      !ribbonSurface&&!separatedPanels&&!separatedWidth&&!partialSurface&&!rootSkinTransition&&
      tetherStretch==0&&bendingStiffness<0&&rootRotation<0&&radiusCurve&&distanceCurve;}
  bool FittedSkin() const {return sourcePanelFit||sourceApronFit;}
  bool NativeBodyOnly() const {return sourceBodyOnly&&runtimeGenerated&&!loop&&multipleLod&&
      originalCount==44&&originalRoots==10&&rootCount==10&&depth==4&&!addedCount&&!meshCount&&!crossCount&&
      graphCount==1&&graphs&&graphs[0].faceCount==0&&graphs[0].lineCount==25&&
      bodyCoverage&&bodyAsset&&bodySpheres&&bodySphereCount==12&&radiusCurve&&distanceCurve&&
      !nativeLayer&&!contactProducer&&!FittedSkin()&&!sourceShortSkin&&!sourceShortSides&&!sourceCoatWaist&&
      !resampledPanel&&!ribbonSurface&&!separatedPanels&&!separatedWidth&&!partialSurface&&!rootSkinTransition&&
      tetherStretch==0&&bendingStiffness<0&&rootRotation<0;}
  const eiem_cloth_graph::OrderContract *nativeGraphOrder=nullptr;
  bool RetainsSourceReference() const {return CoatWaistSkinOnly()||NativeBodyOnly()||ForkCoatGraphOnly();}
  bool CoatBackSkin() const {
    if(!sourceCoatLegs||!runtimeGenerated||!multipleLod||loop||separatedPanels!=3||separatedWidth||
        originalCount!=47||originalRoots!=7||addedCount!=4||rootCount!=11||depth!=6||
        !eiem_cloth_asset::SourceCoatBack(prefabSha,baseSignature)||!meshes||meshCount!=5||
        sourceShortSkin||sourceCoatWaist||FittedSkin()||resampledPanel||ribbonSurface||SharedSkin())return false;
    for(int k=0;k<5;++k) {
      const auto &m=meshes[k];
      if(!m.renderer||strcmp(m.renderer,eiem_cloth_asset::CoatBackRenderers[k])||m.bindingCount||
          m.skinVertices<=0||!m.generatedWeights||!m.generatedIndices||!m.generatedBytes)return false;
    }
    return true;
  }
  bool RetainsBindings() const {return CoatWaistSkinOnly()||CoatBackSkin();}
  bool CoatLegCoverage() const {
    if(!sourceCoatLegs||!runtimeGenerated||nativeLayer||(meshCount&&!CoatBackSkin())||!bodyCoverage||!bodyAsset||!bodyAsset->bones||
        bodySphereCount!=4||!bodySpheres||!eiem_cloth_asset::SourceOriginalCoverageCoat(prefabSha,"MC_Endminm_Coat"))return false;
    const char *names[]{"Bip001_L_Calf","Bip001_R_Calf","Bip001_L_Thigh","Bip001_R_Thigh"};
    const char *parents[]{"Bip001_L_Thigh","Bip001_R_Thigh","Bip001_Pelvis","Bip001_Pelvis"};
    for(int n=0;n<4;++n){const auto &c=bodySpheres[n];if(c.bone<0||c.bone>=bodyAsset->boneCount)return false;
      const auto &b=bodyAsset->bones[c.bone];
      const auto &q=c.rotation;const double norm=double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w;
      if(!b.name||!b.parent||strcmp(b.name,names[n])||strcmp(b.parent,parents[n])||!c.Capsule()||
          !std::isfinite(c.center.x)||!std::isfinite(c.center.y)||!std::isfinite(c.center.z)||!std::isfinite(norm)||std::abs(norm-1)>.001||
          !std::isfinite(c.radius)||!std::isfinite(c.endRadius)||!std::isfinite(c.length)||
          c.radius<=0||c.radius>.25f||c.endRadius<=0||(n<2?c.endRadius>=c.radius:c.endRadius!=c.radius)||
          c.length<=c.radius+c.endRadius||c.length>1)return false;
    }
    const auto &a=bodySpheres[2],&b=bodySpheres[3];
    return std::abs(a.radius-b.radius)<1e-6&&std::abs(a.endRadius-b.endRadius)<1e-6&&std::abs(a.length-b.length)<1e-6&&
        std::abs(a.center.x-b.center.x)<1e-6&&std::abs(a.center.y-b.center.y)<1e-6&&std::abs(a.center.z)<1e-6&&std::abs(b.center.z)<1e-6&&
        a.center.x<0&&std::abs(a.rotation.x)+std::abs(a.rotation.y)+std::abs(a.rotation.z)<1e-6&&
        std::abs(b.rotation.x)+std::abs(b.rotation.y)+std::abs(b.rotation.z)<1e-6;
  }
  bool ForkCoatGraphOnly() const {return sourceForkCoat&&runtimeGenerated&&!sourceCoatLegs&&!loop&&multipleLod&&
      eiem_cloth_asset::SourceForkCoatIdentity(prefabSha,"MC_Coat")&&
      !bodyCoverage&&!bodyAsset&&!bodySphereCount&&!bodySpheres&&!nativeLayer&&!meshCount&&
      originalCount==70&&originalRoots==5&&rootCount==5&&depth==6&&!addedCount&&!crossCount&&graphs&&graphCount>0&&
      !separatedPanels&&!separatedWidth&&!FittedSkin()&&!sourceShortSkin&&!sourceShortSides&&!sourceCoatWaist&&!sourceBodyOnly&&
      !resampledPanel&&!ribbonSurface&&!partialSurface&&!rootSkinTransition&&!contactProducer&&radiusCurve&&distanceCurve&&
      tetherStretch==0&&bendingStiffness<0&&rootRotation<0;}
  bool NativePanelsOnly() const {return runtimeGenerated&&separatedPanels>=2&&separatedPanels<=ClothBoneMaxSeparatedPanels&&!loop&&
      !separatedWidth&&meshCount==0&&(!bodyCoverage||(nativeLayer==2&&bodyAsset&&bodySphereCount==2)||CoatLegCoverage())&&!FittedSkin()&&!sourceShortSkin&&!resampledPanel&&!ribbonSurface;}
  bool UpperCoatPanels() const {return (NativePanelsOnly()||CoatBackSkin())&&CoatLegCoverage();}
  bool NativeRibbonWidth() const {return runtimeGenerated&&separatedWidth&&separatedPanels==3&&!loop&&
      originalCount==45&&originalRoots==7&&depth==6&&addedCount==74&&rootCount==23&&meshCount>0&&meshCount<=8&&
      !bodyCoverage&&!nativeLayer&&!FittedSkin()&&!sourceShortSkin&&!resampledPanel&&!ribbonSurface;}
  bool NativeSkinRetained() const {return SharedSupplier()||NativeBodyOnly()||ForkCoatGraphOnly()||NativePanelsOnly()||(sourceShortSkin&&runtimeGenerated&&(!loop||sourceShortSides)&&
      separatedPanels>=0&&separatedPanels<=3&&meshCount==0&&!bodyCoverage&&!FittedSkin()&&!resampledPanel&&!ribbonSurface);}
  bool SourcePoseLease() const {return FittedSkin()||sourceShortSkin;}
  size_t fixedSkinVertices=0;
  size_t upperAnchorSkinVertices=0;
  float fittedContactRadius=0,contactRadiusScale=0;
  const char *responseConsumer=nullptr,*responseRoot=nullptr;
  const ClothBoneResponseFrame *responses=nullptr;int responseCount=0;
  const ClothBoneResponsePoint *responsePoints=nullptr;int responsePointCount=0;
  const ClothBoneResponseFace *responseFaces=nullptr;int responseFaceCount=0;
  // Untouched 16-sample input for candidates that remap collision depth.
  std::array<float,16> authoredRadiusCurve{};
  int Total() const {return originalCount+addedCount;}
};
inline bool ClothGeneratedLayerPair(const ClothBoneProfile &outer,const ClothBoneProfile &inner) {
  const auto *a=outer.generatedLocal,*b=inner.generatedLocal;
  return eiem_cloth_asset::SourceLongLegPanels(outer)&&eiem_cloth_asset::SourceShortContract(inner)&&a&&b&&
      a->NativePanelsOnly()&&b->NativeSkinRetained()&&a->nativeLayer==2&&b->nativeLayer==1&&
      a->layerPeer&&b->layerPeer&&!strcmp(a->layerPeer,inner.component)&&!strcmp(b->layerPeer,outer.component)&&
      b->contactProducer&&!strcmp(b->contactProducer,outer.component)&&!a->contactProducer&&
      a->layerFaces&&b->layerFaces&&a->layerFaceCount>0&&a->layerFaceCount<=512&&b->layerFaceCount>0&&b->layerFaceCount<=512&&
      a->Total()==42&&b->Total()==(eiem_cloth_asset::SourceShortSides(inner)?36:20)&&b->sourceShortSides==eiem_cloth_asset::SourceShortSides(inner);
}
inline bool ClothGeneratedContactEnvelope(const ClothBoneProfile &outer,const ClothBoneProfile &inner) {
  if(!ClothGeneratedLayerPair(outer,inner)||!eiem_cloth_asset::SourceShortSides(inner))return false;
  const auto &r=*inner.generatedLocal;
  if(!r.radiusCurve||!std::isfinite(r.layerContactScale)||r.layerContactScale<=0||r.layerContactScale>1||
      !std::isfinite(r.layerContactRequired)||r.layerContactRequired<=0||r.layerContactRequired>.15f||
      r.layerContactSamples<100||r.layerContactSamples>100000||
      !std::isfinite(r.layerContactClearanceLimit)||r.layerContactClearanceLimit<=0||r.layerContactClearanceLimit>1||
      r.layerContactScale>r.layerContactClearanceLimit||!std::isfinite(r.layerContactClearanceGap)||r.layerContactClearanceGap<0||
      !r.layerContactClearanceChecks||r.layerContactClearanceChecks>1000000||r.layerContactPreloaded>r.layerContactClearanceChecks||
      r.layerContactClearanceKind<0||r.layerContactClearanceKind>3)return false;
  for(int n=0;n<16;++n)if(!std::isfinite(r.radiusCurve[n])||r.radiusCurve[n]<=0||r.radiusCurve[n]>.1f||
      r.radiusCurve[n]*r.layerContactScale<.005f-1e-6f)return false;
  return true;
}

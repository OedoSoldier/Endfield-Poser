#pragma once
#include "cloth_bonecloth_profile.h"
#include "cloth_bonecloth_source_versions.h"
#include <cstring>
#include <cstdio>
namespace eiem_cloth_asset {
inline constexpr const char *MiminoPrefab="a36b5f06d22e8a49fd0c50f54365c0887d80364009e5678a55640077e3c1f41a";
inline bool SourceMiminoCoat(const char *sha,const char *component) {
  return sha&&component&&!strcmp(sha,MiminoPrefab)&&!strcmp(component,"MBC_Mimino_Cloth_Coat");
}
// Both panels form one open jacket. Across the hips the new diagonals cut
// through the fold: keep the source Point contacts and only add connections.
inline bool SourceMiminoJacket(const ClothBoneProfile &p) {
  return SourceMiminoCoat(p.prefabSha,p.component)&&p.runtimeGenerated&&!p.generatedLocal&&!p.loop&&
      p.signature&&!strcmp(p.signature,"b05737f7b5a8d34bcdc527561d68e995ce114ba4612e48b5f4080edc8982ebd3")&&
      p.rootCount==6&&p.depth==4&&p.bones&&p.boneCount==36&&!p.candidateAttributes&&
      p.candidateIgnored&&p.candidateIgnoredCount==8&&p.originalExcludedCount==3&&p.excludedBranchCount==3&&
      p.nativeGraphs&&p.nativeGraphCount==2&&p.EffectiveCount()==24&&p.FaceCount()==30&&
      p.nativeGraphs[1].faceCount==30&&p.colliders&&p.colliderCount==11;
}
inline constexpr const char *SweetpiePrefab="e9127b5b19a416823ea65891c84f078d6d0e92c45bc3625ef447e0e40c00c202";
// The short three-column jackets curve around the thighs. Straight collision
// edges bridge the fold and reach the leg well before the fabric does.
inline bool SourceSweetpieJacket(const ClothBoneProfile &p) {
  if(!p.runtimeGenerated||p.generatedLocal||p.loop||!p.component||!p.signature||!p.prefabSha||
      strcmp(p.prefabSha,SweetpiePrefab)||p.rootCount!=3||p.depth!=5||!p.bones||
      !p.candidateIgnored||!p.nativeGraphs||p.nativeGraphCount!=2||p.FaceCount()!=16)return false;
  const bool left=!strcmp(p.component,"MC_sweetpie_jacket_L");
  if(!left&&strcmp(p.component,"MC_sweetpie_jacket_R"))return false;
  return p.boneCount==(left?20:16)&&p.candidateIgnoredCount==(left?5:1)&&p.EffectiveCount()==15&&
      p.colliderCount==(left?13:12)&&!strcmp(p.signature,left?
          "70d7be26d7e764e2ab547c1a26478e9a989863763bad774c64f45094edd90fcd":
          "f73389f4140e61af302032848434ebed372961a1c1b7319ab08dad1a4d3b52a2");
}
inline int SourceCoatColliderAlias(const ClothBoneProfile &p,int index) {
  // This source's left jacket lists the very same pelvis ColliderComponent
  // twice (slots 5 and 12). Preserve its source order and restoration slots;
  // matching names alone must never authorize a duplicate live object.
  if(index!=12||!p.runtimeGenerated||!p.prefabSha||!p.component||!p.colliders||p.colliderCount!=13||
      strcmp(p.prefabSha,SweetpiePrefab)||
      strcmp(p.component,"MC_sweetpie_jacket_L"))return -1;
  for(int n:{5,12}){const auto &c=p.colliders[n];if(!c.name||!c.parent||c.parentIsAnimator||
      strcmp(c.name,"Bip001_Pelvis")||strcmp(c.parent,"Bip001"))return -1;}
  return 5;
}
inline constexpr ClothSourceRevision MingheSkirtRevisions[]{
  {"df58f5235879c3a94a9703e5b397ca27c0e320d7e522a80dd9ff65414508c40e",
   "4155ff242289d92aad6481767c693e2a1a6818ef1077560c8ca732f7eb8089be"},
  {"80df0f984994e67eed92111bfede0e3a5832027002f460ae7cf6ca94e38885d2",
   "e69247de139ae3b15496c06f03cc591c1ca6c29b4162c713b1c8a865d6c59279"},
  {"9211855ba42ee1e32582926184623b96db61edee0840919c1f9b90ec0c9e3d9e",
   "86b600f406e89b5108e6e95ce30c19ecf6491175ad54a80903529f211e62bc5b"},
};
inline bool SourceMinghePrefab(const char *sha) {
  return sha&&(!strcmp(sha,"9c582aa500cb1f8252e2d0833199ba45ef11fa897b19b3df123dcd769827b59c")||
      SourceSignature(MingheSkirtRevisions,sha));
}
inline bool SourceMingheCoat(const char *sha,const char *component) {
  return SourceMinghePrefab(sha)&&component&&!strcmp(component,"MC_minghe_Skirt");
}
// The authored fixed region reaches below the hips. Release only its ten
// interior inputs in the private candidate; keep the six upper torso mounts,
// source selection, skin, separate ribbons and offset collider leaves intact.
inline bool SourceMingheCoatSelection(const ClothBoneProfile &p) {
  if(!SourceMingheCoat(p.prefabSha,p.component)||!p.runtimeGenerated||!p.runtimeFixedForks||
      !p.runtimeForkCoat||p.runtimeSeparatedCoat||p.loop||!p.candidateAttributes||
      !p.bones||p.boneCount!=60||p.rootCount!=6||p.depth!=7||!p.roots||!p.originalRoots||
      p.candidateIgnoredCount!=6||!p.candidateIgnored||p.foreignIgnoredCount||p.ownershipCount||
      p.inputAnchorCount||p.sourceBranchCount||p.prebuildId||p.releasedFixedCount||p.generatedLocal||
      p.originalExcludedCount!=13)return false;
  bool points[2][4][7]{},helpers[2][3]{};int fixed=0,moving=0,roots=0,ignored=0;
  for(int n=0;n<p.boneCount;++n) {
    const auto &b=p.bones[n];if(!b.name||!b.parentName||strlen(b.name)<21)return false;
    const char side=b.name[6],chain=b.name[13];const int row=b.name[16]-'0';
    if((side!='L'&&side!='R')||chain<'a'||chain>'d'||row<0||row>6||(chain=='d'&&row==0))return false;
    char name[64]{},parent[64]{};std::snprintf(name,sizeof(name),"cloth_%c_coat_%c_%02d_jnt",side,chain,row);
    const bool passive=p.Passive(n);const int s=side=='R',c=chain-'a';
    if(passive) {
      if(chain!='d'||row<4||helpers[s][row-4]||b.attribute!=2||b.column!=-1||b.depth!=-1)return false;
      helpers[s][row-4]=true;++ignored;std::snprintf(parent,sizeof(parent),"%s",name);
      std::snprintf(name,sizeof(name),"%s_%s",parent,row==4?"collider":"collder");
      for(int k=0;k<p.boneCount;++k)if(p.bones[k].parent==n)return false;
    } else {
      if(points[s][c][row]||b.depth!=row||b.column<0||b.column>=6)return false;
      points[s][c][row]=true;
      const int attr=(row<=1||(chain=='a'&&row==2))?1:2;
      if(b.attribute!=attr)return false;
      fixed+=attr==1;moving+=attr==2;
      if(!row) {
        if(b.parent!=-1||p.roots[b.column]!=n)return false;
        int count=0;for(int k=0;k<6;++k)count+=p.originalRoots[k]==n;if(count!=1)return false;
        std::snprintf(parent,sizeof(parent),"Bip001_Spine");++roots;
      } else std::snprintf(parent,sizeof(parent),"cloth_%c_coat_%c_%02d_jnt",side,chain=='d'&&row==1?'c':chain,row-1);
    }
    if(strcmp(b.name,name)||strcmp(b.parentName,parent)||
        p.candidateAttributes[n]!=(passive||row?2:1))return false;
    if(passive||row) {
      if(b.parent<0||b.parent>=n||!p.bones[b.parent].name||strcmp(p.bones[b.parent].name,parent))return false;
      if(!passive&&p.bones[b.parent].column!=b.column)return false;
    }
  }
  return fixed==16&&moving==38&&roots==6&&ignored==6;
}
// Both versions use the same torso mounts and leg coverage. Only the
// verified back-fold revision can publish private meshes.
inline constexpr ClothSourceRevision CoatBackRevisions[]{
  {"1dc14c50078c9b085bba2f42d82479f18a08eb55e1c1270bbd23cea114b17d7b",
   "f1310423797b54a18f105fbe1c96b3a67d6f8a0742be008f8293be9c1f062238"},
};
inline bool SourceOriginalCoverageCoat(const char *sha,const char *component) {
  return sha&&component&&!strcmp(component,"MC_Endminm_Coat")&&
      (!strcmp(sha,"df16c2a933748015a9ed62661054c56acfe53f7893a93cf82a8472a946dea3fc")||
       SourceSignature(CoatBackRevisions,sha));
}
inline bool SourceCoatBack(const char *sha,const char *signature) {
  return SourceRevisionMatches(CoatBackRevisions,sha,signature);
}
inline constexpr const char *CoatBackRenderers[]{
    "S_actor_endminm_cloth_01_lod0","S_actor_endminm_cloth_01_lod1","S_actor_endminm_cloth_01_lod2",
    "S_actor_endminm_cloth_01_lod3","S_actor_endminm_cloth_01_shadowProxyDesktop"};
inline bool OriginalCoverageCoatEligible(bool source,unsigned required,unsigned listed,unsigned covered) {
  return source&&(required&3)!=0&&(listed&covered&3)==3&&(required&~covered&~12u)==0;
}
inline constexpr ClothSourceRevision ForkCoatRevisions[]{
  {"4f8e69c8fc479d98e3a6df946e5c3d2e88cc6fc296669f6ffc5207ae1a63a314",
   "79c9b9bda399520e61eca22681b4085262ade5e8672e814873a04229908c9131"},
  {"1c2b86d9919d363c8d72477711b93af9e254636486158427821722d6a8d3329a",
   "740a9f5738cd108762fb3beeb447a6c6d153122d25e5faa634b1731d136ab367"},
  {"c60fbcaacd8211fb18bec22302b418b7a10ad510131fb44e2bb1568d9bd94e9f",
   "67db6b3faa3fd2a3dfe0b9d8e80aecccd387091e3a51b4d7df2b98d4f0784b69"},
};
inline bool SourceForkCoatIdentity(const char *sha,const char *component) {
  return SourceSignature(ForkCoatRevisions,sha)&&component&&!strcmp(component,"MC_Coat");
}
inline bool SourceForkCoatVersion(const char *sha,const char *signature) {
  return SourceRevisionMatches(ForkCoatRevisions,sha,signature);
}
inline bool SourceCoatThighColliders(const ClothBoneProfile &p) {
  if(!SourceOriginalCoverageCoat(p.prefabSha,p.component)||!p.colliders||p.colliderCount!=5)return false;
  const char *names[]{"Bip001_L_Thigh","Bip001_R_Thigh"};
  for(int side=0;side<2;++side){int count=0;for(int n=0;n<p.colliderCount;++n){const auto &c=p.colliders[n];
    if(c.name&&!strcmp(c.name,names[side])){if(c.parentIsAnimator||!c.parent||strcmp(c.parent,"Bip001_Pelvis"))return false;++count;}}
    if(count!=1)return false;
  }return true;
}
inline bool SourceCoatThighCollider(const ClothBoneProfile &p,size_t n) {
  if(n>=size_t(p.colliderCount)||!SourceCoatThighColliders(p))return false;
  const auto name=p.colliders[n].name;return name&&(!strcmp(name,"Bip001_L_Thigh")||!strcmp(name,"Bip001_R_Thigh"));
}
// Validate the untouched authored selection before preparing a separate
// candidate. Its hanging points move one joint upward; the waist stays free.
inline bool SourceUpperCoatFront(const ClothBoneProfile &p) {
  if(!SourceOriginalCoverageCoat(p.prefabSha,p.component)||!p.runtimeGenerated||p.loop||
      p.runtimeFixedForks||p.runtimeForkCoat||p.runtimeSeparatedCoat||p.candidateAttributes||
      !p.bones||p.boneCount!=47||p.rootCount!=7||p.depth!=6||!p.roots||!p.originalRoots||
      p.inputAnchorCount||p.sourceBranchCount||p.candidateIgnoredCount||p.foreignIgnoredCount||
      p.ownershipCount||p.prebuildId||p.releasedFixedCount)return false;
  constexpr int starts[]{0,7,14,20,27,34,41},ends[]{7,14,20,27,34,41,47};
  constexpr int fixed[]{2,9,15,21,29,36,42};
  const char *names[]{"clothes_pifeng_L_a_0_jnt","clothes_pifeng_L_b_0_jnt","clothes_pifeng_L_c_0_jnt",
      "clothes_pifeng_M_a_0_jnt","clothes_pifeng_R_a_0_jnt","clothes_pifeng_R_b_0_jnt","clothes_pifeng_R_c_0_jnt"};
  for(int c=0;c<7;++c) {
    const auto &root=p.bones[starts[c]];
    if(p.originalRoots[c]!=starts[c]||!root.name||strcmp(root.name,names[c])||
        !root.parentName||strcmp(root.parentName,"Bip001_Spine2"))return false;
    int matches=0;for(int k=0;k<7;++k)matches+=p.roots[k]==fixed[c];if(matches!=1)return false;
    for(int n=starts[c];n<ends[c];++n) {
      const auto &b=p.bones[n];const int attribute=n<fixed[c]?0:(n==fixed[c]||n==3||n==30)?1:2;
      if(b.parent!=(n==starts[c]?-1:n-1)||b.attribute!=attribute||
          b.depth!=(attribute?n-fixed[c]:-1)||b.column!=(attribute?p.bones[fixed[c]].column:-1))return false;
      if(n>starts[c]&&(!b.parentName||!p.bones[n-1].name||strcmp(b.parentName,p.bones[n-1].name)))return false;
    }
  }
  return p.bones[3].name&&p.bones[30].name&&
      !strcmp(p.bones[3].name,"clothes_pifeng_L_a_3_jnt")&&!strcmp(p.bones[30].name,"clothes_pifeng_R_a_3_jnt");
}
inline bool SourceUpperCoatRelease(const ClothBoneProfile &p,int n) {
  return n>=0&&n<p.boneCount&&SourceUpperCoatFront(p)&&
      (p.bones[n].attribute==1||n==1||n==8||n==28||n==35);
}
inline int SourceUpperCoatRoot(const ClothBoneProfile &p,int n) {
  if(!SourceUpperCoatFront(p))return -1;
  for(int c=0;c<p.rootCount;++c){int root=p.roots[c];while(p.bones[root].parent>=0)root=p.bones[root].parent;
    if(root==n)return c;}
  return -1;
}
inline void SourceUpperCoatSelection(const ClothBoneProfile &p,int n,ClothBoneAsset &bone) {
  if(!SourceUpperCoatFront(p)||n<0||n>=p.boneCount)return;
  const int column=SourceUpperCoatRoot(p,n);
  if(column>=0){bone.attribute=1;bone.column=column;bone.depth=0;}
  else {int root=n,depth=0;while(p.bones[root].parent>=0){root=p.bones[root].parent;++depth;}
    const int c=SourceUpperCoatRoot(p,root);if(c>=0){bone.attribute=2;bone.column=c;bone.depth=depth;}}
}
inline int SourceUpperCoatPromoted(const ClothBoneProfile &p) {return SourceUpperCoatFront(p)?11:0;}
inline bool SourceSeparatedCoat(const ClothBoneProfile &p) {
  if(!p.runtimeSeparatedCoat||!p.runtimeGenerated||p.loop||p.runtimeFixedForks||p.runtimeForkCoat||p.candidateAttributes||
      !p.bones||p.boneCount<12||p.boneCount>128||p.rootCount<4||p.rootCount>12||p.depth<3||p.depth>16||
      !p.roots||!p.originalRoots||!p.releasedFixed||p.releasedFixedCount<1||p.releasedFixedCount>6||
      p.inputAnchorCount||p.sourceBranchCount||p.candidateIgnoredCount||p.ownershipCount||p.prebuildId||
      p.foreignIgnoredCount||p.originalExcludedCount||p.excludedBranchCount||p.prebuildOmittedCount||p.runtimeUnowned||p.runtimeBodyOnly||
      (p.legListedMask&3)!=3)return false;
  for(int k=0;k<p.releasedFixedCount;++k) {
    const int n=p.releasedFixed[k];if(n<0||n>=p.boneCount)return false;
    for(int j=0;j<k;++j)if(p.releasedFixed[j]==n)return false;
    const auto &b=p.bones[n];if(b.attribute!=1||b.depth!=1||b.parent<0||b.parent>=p.boneCount)return false;
    const auto &root=p.bones[b.parent];if(root.attribute!=1||root.depth||root.parent!=-1||root.column!=b.column)return false;
    bool declared=false;for(int c=0;c<p.rootCount;++c)declared|=p.originalRoots[c]==b.parent;if(!declared)return false;
    int children=0,rootChildren=0;
    for(int j=0;j<p.boneCount;++j){rootChildren+=p.bones[j].parent==b.parent;if(p.bones[j].parent==n){++children;
        if(p.bones[j].attribute!=2||p.bones[j].depth!=2||p.bones[j].column!=b.column)return false;}}
    if(children!=1||rootChildren!=1)return false;
  }
  return true;
}
inline constexpr const char *InactiveCoatPrefab="956b1a30c1af649b824758d47b397c8d29caacddf7faf0081bb861ce40e4c960";
inline constexpr const char *InactiveCoatSignature="8444f74cec8f46527eb829435f18dc3267cc9b4a8d4326256280f9234806b2c6";
inline constexpr ClothSourceRevision InactiveCoatRevisions[]{
  {InactiveCoatPrefab,InactiveCoatSignature},
  {"82b810a00ca4e0ca1a143e51451cdc2664627c0a4ea8f811bdfa732ce61021b4",
   "f6bfac0858c1312a6af1dcac9099b37c483fdec30ebba187ecf874c5ff261e21"},
  {"0396becee29193c109e21314e862f8200a57b35aa4e6e09625fc6c6f81168946",
   "8a01d685af2122f493c0b02f959079363f265ee2b545c3f0418c8762aee3914a"},
};
inline bool SourceInactiveCoatIdentity(const char *sha) {
  return SourceSignature(InactiveCoatRevisions,sha)!=nullptr;
}
inline bool SourceInactiveCoatVersion(const char *sha,const char *signature) {
  return SourceRevisionMatches(InactiveCoatRevisions,sha,signature);
}
inline bool SourceInactiveCoat(const ClothBoneProfile &p) {
  if(!p.runtimeGenerated||!p.candidateAttributes||p.runtimeFixedForks||p.runtimeForkCoat||p.loop||
      !p.bones||p.boneCount!=24||p.rootCount!=6||p.depth!=4||!p.roots||!p.originalRoots||
      p.inputAnchorCount||p.sourceBranchCount||p.candidateIgnoredCount||p.ownershipCount||
      !p.prefabSha||!p.signature||!p.component||strcmp(p.component,"MC_Lifeng_Coat")||
      !SourceInactiveCoatVersion(p.prefabSha,p.signature))return false;
  const char *names[]{"L_skirtA_01_jnt","L_skirtB_01_jnt","L_skirtC_01_jnt","R_skirtA_01_jnt","R_skirtB_01_jnt","R_skirtC_01_jnt"};
  for(int c=0;c<6;++c) {
    if(p.originalRoots[c]!=c*4||!p.bones[c*4].name||strcmp(p.bones[c*4].name,names[c]))return false;
    for(int d=0;d<4;++d){const int n=c*4+d;const auto &b=p.bones[n];
      if(b.parent!=(d?n-1:-1)||b.attribute!=(d?(c>=4?0:2):1)||p.candidateAttributes[n]!=(d?2:1)||
          b.depth!=d||b.column<0||b.column>=6||p.roots[b.column]!=c*4||
          (!d&&(!b.parentName||strcmp(b.parentName,"Bip001_Spine1"))))return false;
    }
  }
  return true;
}
inline bool SourceForkCoatFront(const ClothBoneProfile &p) {
  if(!p.runtimeGenerated||!p.runtimeForkCoat||!p.runtimeFixedForks||p.loop||p.candidateAttributes||
      !p.bones||p.boneCount!=70||p.rootCount!=5||p.depth!=6||!p.roots||!p.originalRoots||
      !p.nativeGraphOrder||p.nativeGraphCount<1||p.inputAnchorCount||p.sourceBranchCount||
      !p.prefabSha||!p.signature||!p.component||strcmp(p.component,"MC_Coat")||
      !SourceForkCoatVersion(p.prefabSha,p.signature))return false;
  const int roots[]{60,44,27,0,17};for(int k=0;k<5;++k)if(p.roots[k]!=roots[k])return false;
  int fixed=0,move=0;for(int n=0;n<70;++n){fixed+=p.bones[n].attribute==1;move+=p.bones[n].attribute==2;}
  if(fixed!=9||move!=27)return false;
  for(int n:{1,45}) {
    const auto &b=p.bones[n];
    if(p.Passive(n)||p.Foreign(n)||b.attribute!=1||b.depth!=1||b.parent!=n-1||p.bones[n-1].attribute!=1||
        p.bones[n-1].depth||p.bones[n-1].parent!=-1||!b.name||
        strcmp(b.name,n==1?"clothes_pifeng_R_b_1_jnt":"clothes_pifeng_L_b_1_jnt"))return false;
    for(int child:{n+1,n+5})if(p.bones[child].parent!=n||p.bones[child].attribute!=2)return false;
  }
  for(int n:{18,61}) {
    const auto &b=p.bones[n],&parent=p.bones[n-1],&child=p.bones[n+1];
    if(p.Passive(n)||p.Foreign(n)||b.attribute!=1||b.depth!=1||b.parent!=n-1||
        parent.attribute!=1||parent.depth!=0||parent.parent!=n-2||p.bones[n-2].attribute!=0||
        child.parent!=n||child.attribute!=2||child.depth!=2||parent.column!=b.column||child.column!=b.column||
        !b.name||strcmp(b.name,n==18?"clothes_pifeng_R_a_2_jnt":"clothes_pifeng_L_a_2_jnt"))return false;
    int children=0;for(int k=0;k<70;++k)if(p.bones[k].parent==n)++children;if(children!=1)return false;
  }
  return true;
}
inline bool SourceForkCoatRelease(const ClothBoneProfile &p,int n) {
  return (n==1||n==17||n==18||n==45||n==60||n==61)&&SourceForkCoatFront(p);
}
inline bool SourceForkCoatRoot(const ClothBoneProfile &p,int n) {
  return (n==16||n==59)&&SourceForkCoatFront(p);
}
inline void SourceForkCoatSelection(const ClothBoneProfile &p,int n,ClothBoneAsset &bone) {
  if(!SourceForkCoatFront(p))return;
  if(SourceForkCoatRoot(p,n)){bone.attribute=1;bone.depth=0;bone.column=p.bones[n+1].column;}
  else {if(SourceForkCoatRelease(p,n))bone.attribute=2;
    if(bone.attribute&&(bone.column==p.bones[17].column||bone.column==p.bones[60].column))++bone.depth;}
}
inline int SourceForkCoatPromoted(const ClothBoneProfile &p) {return SourceForkCoatFront(p)?2:0;}
inline int SourceCoatInputs(const ClothBoneProfile &p,int (&out)[32]) {
  if(SourceMingheCoatSelection(p)){int count=0;for(int n=0;n<p.boneCount;++n)
      if(p.bones[n].attribute==1&&p.candidateAttributes[n]==2)out[count++]=n;return count;}
  if(SourceUpperCoatFront(p)){int count=0;for(int n=0;n<p.boneCount;++n)
      if(SourceUpperCoatRelease(p,n)||SourceUpperCoatRoot(p,n)>=0)out[count++]=n;return count;}
  if(SourceSeparatedCoat(p)){for(int k=0;k<p.releasedFixedCount;++k)out[k]=p.releasedFixed[k];return p.releasedFixedCount;}
  if(SourceForkCoatFront(p)){int count=0;for(int n=0;n<p.boneCount;++n)
      if(SourceForkCoatRelease(p,n)||SourceForkCoatRoot(p,n))out[count++]=n;return count;}
  if(SourceInactiveCoat(p)){int count=0;for(int n=16;n<24;++n)if(n%4)out[count++]=n;return count;}
  return 0;
}
}

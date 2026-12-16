#pragma once
// These policies share one private AnimationCurve and the same checks on
// source, candidate and restored teams. All other components keep their curve.
static bool ClothBonePrivateRadius(const ClothBoneRuntime &s) {
  return s.profile&&(eiem_cloth_asset::SourceMingheCoatSelection(*s.profile)||
      ClothBoneOriginalCoverageCoat(s)||ClothBoneSleevePolicy(s));
}
static bool ClothRadiusRead(void *box,float (&curve)[16]) {
  if(!box||!ClothInputTeamField(box,"radiusCurveData","Unity.Mathematics.float4x4",curve))return false;
  for(float v:curve)if(!std::isfinite(v)||v<=0||v>.2f)return false;
  return true;
}
static bool ClothRadiusFrom(void *data,float (&curve)[16]) {
  void *box=nullptr;
  return data&&ClothInvoke(SurfaceMethod(il2cpp_object_get_class(data),"GetClothParameters",
      "BeyondDynamicBone.ClothParameters"),data,nullptr,box)&&ClothRadiusRead(box,curve);
}
static bool ClothRadiusSame(const float (&a)[16],const float (&b)[16]) {
  for(int n=0;n<16;++n)if(!std::isfinite(a[n])||!std::isfinite(b[n])||fabsf(a[n]-b[n])>1e-6f)return false;
  return true;
}
static bool ClothBoneRadiusConfigure(void *data,void *original) {
  auto &s=ClothBoneState();if(!ClothBonePrivateRadius(s))return true;
  const bool sleeve=ClothBoneSleevePolicy(s),coat=ClothBoneOriginalCoverageCoat(s);
  const float sourceValue=coat?.08f:.1f,targetValue=sleeve?.1f:.08f;
  if(!ClothOnMainThread()||!s_clothSurfaceAtBoundary||s_clothInputUpdateDepth!=1||!ClothOwns(s.owner)||
      s.stopRequested||s.privateRadiusConfigured||(!sleeve&&!ClothBoneForkCoat(s))||
      !data||!original||data==original||data!=CollisionGc(s.candidateData)||original!=CollisionGc(s.data))return false;
  constexpr auto ct="BeyondDynamicBone.CurveSerializeData";
  void *source=nullptr,*oldKeys=nullptr,*copy=nullptr,*check=nullptr;
  float value=0,afterValue=0,sourceCurve[16]{},initial[16]{},after[16]{},actual[16]{},expected[16]{};
  bool use=false,afterUse=false;
  if(!ClothField(original,"radius",ct,source)||!source||
      !ClothField(source,"value","System.Single",value)||!std::isfinite(value)||fabsf(value-sourceValue)>1e-6f||
      !ClothField(source,"useCurve","System.Boolean",use)||!use||
      !ClothField(source,"curve","UnityEngine.AnimationCurve",oldKeys)||!oldKeys||
      !ClothRadiusFrom(original,sourceCurve)||!ClothRadiusFrom(data,initial)||
      !ClothRadiusSame(sourceCurve,initial))return false;
  if(coat||sleeve) {
    const auto &r=*s.local.recipe;
    if(!r.radiusCurve)return false;
    for(int n=0;n<16;++n) {
      const float authored=r.authoredRadiusCurve[n],radius=r.radiusCurve[n];
      if(!std::isfinite(authored)||fabsf(authored-sourceCurve[n])>1e-6f||
          !std::isfinite(radius)||radius<=0||radius>authored||
          (sleeve&&radius!=(n?authored:(std::min)(authored,ClothSleeveRootRadius))))return false;
      expected[n]=radius;
    }
  } else for(int n=0;n<16;++n)expected[n]=(std::min)(MingheCoatContactRadius(n/15.f),sourceCurve[n]);
  auto cls=il2cpp_object_get_class(oldKeys);
  auto ctor=SurfaceMethod(cls,".ctor","System.Void");
  auto add=SurfaceMethod(cls,"AddKey","System.Int32","System.Single","System.Single");
  auto length=SurfaceMethod(cls,"get_length","System.Int32");
  if(!ctor||!add||!length||!il2cpp_object_new)return false;
  // Never mutate the shared source AnimationCurve. Unity creates and owns the
  // new key storage; no native struct layout or conversion hook is involved.
  void *keys=il2cpp_object_new(cls),*unused=nullptr;
  if(!ClothBoneHold(keys)||!ClothInvoke(ctor,keys,nullptr,unused))return false;
  for(int n=0;n<16;++n){float t=n/15.f;
    float normalized=expected[n]/targetValue;void *args[]{&t,&normalized},*box=nullptr;int index=-1;
    if(!ClothInvoke(add,keys,args,box)||!box)return false;
    memcpy(&index,(char*)box+16,sizeof(index));if(index!=n)return false;
  }
  int count=0;
  if(!ClothValue(length,keys,count)||count!=16||
      !SurfaceCloneField(data,original,"radius",ct)||!ClothField(data,"radius",ct,copy)||!copy||copy==source||
      !SurfaceReference(copy,"curve","UnityEngine.AnimationCurve",keys)||
      !SurfaceScalar(copy,"value","System.Single",targetValue)||!SurfaceScalar(copy,"useCurve","System.Boolean",true)||
      !ClothRadiusFrom(data,actual)||!ClothRadiusSame(actual,expected)||
      !ClothRadiusFrom(original,after)||!ClothRadiusSame(sourceCurve,after)||
      !ClothField(original,"radius",ct,check)||check!=source||
      !ClothField(source,"value","System.Single",afterValue)||value!=afterValue||
      !ClothField(source,"useCurve","System.Boolean",afterUse)||use!=afterUse||
      !ClothField(source,"curve","UnityEngine.AnimationCurve",check)||check!=oldKeys)return false;
  s.privateRadiusSource=ClothBoneHold(source);s.privateRadiusCandidate=ClothBoneHold(copy);
  if(!s.privateRadiusSource||!s.privateRadiusCandidate)return false;
  memcpy(s.privateRadiusOriginal,sourceCurve,sizeof(sourceCurve));memcpy(s.privateRadiusExpected,expected,sizeof(expected));
  s.privateRadiusConfigured=true;
  Log("[CLOTH-BONE-RADIUS] stage=contact-envelope-configured component=%s policy=%s upperRadius=%g/%g lowerRadius=%g/%g sourceCurveUntouched=1 TeamReadbackPending=1 visualVerified=0",
      s.profile->component,coat?"original-coat-depth":sleeve?"sleeve-root-taper":"PMX-row-thickness",
      expected[0],sourceCurve[0],expected[15],sourceCurve[15]);
  return true;
}
static bool ClothBoneRadiusMatches(const ClothBoneRuntime &s,int slot,void *box) {
  if(!ClothBonePrivateRadius(s))return !s.privateRadiusConfigured;
  if(slot<0||slot>2)return false;
  if(!s.privateRadiusConfigured)return slot!=1;
  if(slot==1&&!ClothOwns(s.owner))return false;
  const auto data=CollisionGc(slot==1?s.candidateData:s.data);
  const auto expectedObject=CollisionGc(slot==1?s.privateRadiusCandidate:s.privateRadiusSource);
  void *object=nullptr;float actual[16]{};
  return expectedObject&&ClothField(data,"radius","BeyondDynamicBone.CurveSerializeData",object)&&object==expectedObject&&
      ClothRadiusRead(box,actual)&&ClothRadiusSame(actual,slot==1?s.privateRadiusExpected:s.privateRadiusOriginal);
}

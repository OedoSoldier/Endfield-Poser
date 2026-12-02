#pragma once
#include "game/mmd_player.h"
#include "game/squad.h"
#include "math/mmd_squad.h"

struct MmdSquadSlot {
  bool enabled=true,mirrorMotion=false;
  mmd::MotionClip clip;
  mmd::MotionIssues boneIssues;
  int issueRevision = -1;
  std::shared_ptr<const blender_bridge::Clip> edited;
  std::set<std::string> faceOverrides;
  bool content() const {return edited||!clip.empty();}
  bool body() const {return edited||!clip.bones.empty();}
  std::string file,member,status;
  std::string calibration=u8"待读取校准";
  void *calibrationAnimator=nullptr;
  uint64_t calibrationSerial=0;
  double nextCalibration=0;
  bool calibrated=false;
  Vec3 offset{};
  float yaw=0,scale=1,height=0;
};
struct MmdSquadActor {
  poser_squad::Member member;
  MmdSession saved;
  std::vector<AllBone> bones;
  mmd::RetargetProfile profile;
  std::vector<bool> nativeScaleTracks;
  mmd::RetargetProfile playbackProfile;
  std::vector<int> editedBoneMap;
  mmd::EditedEyes editedEyes;
  blender_bridge::Frame sample;
  bool nativeSample=false;
  mmd::Retargeter mapper;
  std::string thumbStatus;
  std::shared_ptr<SMCActorState> face;
  bool editorFace=false;
  std::map<std::string,MmdMorphMapping> morphs;
  std::shared_ptr<const character_face::Profile> faceProfile;
  uint64_t faceGeneration=0;
  size_t libraryCount=0;
  bool faceHierarchyReady=false;
  float scale=.08f;
};
struct MmdSquadPlayer {
  bool show=false,hotkeys=false,active=false,refresh=true,loading=false;
  bool inPlace=false,stopRequested=false;
  bool autoScale=true;
  bool editing=false,previewReady=false,previewPlaying=false;
  std::array<blender_bridge::Frame,4> previewFrames;
  mmd_terrain::Settings terrain;
  float scale=.08f,height=0;
  mmd::IkMode ikMode=mmd::IkMode::FollowMotion;
  mmd::Timeline timeline;
  mmd::DeferredStart pending;
  void *pendingEntity=nullptr;
  double pendingDeadline=0;
  mmd::SquadIdentity pendingRoster;
  mmd::SquadAnchor anchor;
  mmd::SquadIdentity identity;
  mmd::RigDefinition rig;
  std::array<MmdSquadSlot,4> slots;
  std::array<std::unique_ptr<MmdSquadActor>,4> actors;
  poser_squad::Snapshot roster;
  std::future<MmdLoadResult> loader;
  std::string status=u8"读取小队后，按第 1–4 位分配动作";
  uint64_t cameraSession=0;
  void *cameraOwner=nullptr;
  std::shared_ptr<GripReferences> cameraReferences;
  float cameraHeight=0;
  int cameraFollow=0;
  double nextRefresh=0;
};
static MmdSquadPlayer &g_squad=*new MmdSquadPlayer;

static void MmdSquadCancelStart() {
  auto &s=g_squad;s.pending.cancel();s.pendingEntity=nullptr;s.pendingDeadline=0;s.pendingRoster={};
}
static void MmdSquadQueueStart() {
  auto &s=g_squad;
  if(!s.pending.active) {s.pending.play();s.pendingDeadline=0;}
  if(!s.pendingDeadline) {s.pendingEntity=MmdSelectedEntity();s.pendingDeadline=MmdNow()+20.;s.pendingRoster={};}
}
static bool MmdSquadPendingValid() {
  auto &s=g_squad;
  if(s.pending.active&&((s.pendingEntity&&s.pendingEntity!=MmdSelectedEntity())||MmdNow()>=s.pendingDeadline)) {
    const bool expired=MmdNow()>=s.pendingDeadline;MmdSquadCancelStart();
    s.status=expired?u8"小队加载等待超时，请确认队员已进入场景后重试":u8"操控角色已再次切换，已取消此前的多人播放请求";
    return false;
  }
  return true;
}

static bool MmdSquadClothMayAdjustAnchor(void *transform) {
  if(!transform || !s_clothActorIndex || s_clothActorIndex>4)return false;
  const auto &actor=g_squad.actors[s_clothActorIndex-1];
  if(!actor || transform==actor->saved.root)return false;
  for(int role:actor->profile.roles)
    if(role>=0 && role<int(actor->bones.size()) && actor->bones[role].transform==transform)return false;
  const auto &write=actor->mapper.output.write;
  for(size_t n=0;n<actor->bones.size()&&n<write.size();++n)
    if(write[n] && actor->bones[n].transform==transform)return false;
  if(actor->member.animator==g_charAnimator)
    for(const auto &bone:s_accessoryBones)if(bone.transform==transform&&bone.locked)return false;
  return true;
}
static void MmdSquadPrepareCloth() {
  for(unsigned n=0;n<4;++n)if(g_squad.actors[n]) {
    auto &a=*g_squad.actors[n];ClothActorScope scope(n+1);
    auto &request=s_ClothActorRequest.Get();request.entity=a.member.entity;request.animator=a.member.animator;
    // Capture native settings before the squad animation writers are disabled.
    ClothRequestPlayback(true,a.member.animator!=g_charAnimator || !g_frozen);
  }
}

static bool MmdSquadClothHolding() {
  for(unsigned n=0;n<4;++n)if(g_squad.actors[n]) {
    ClothActorScope scope(n+1);
    if(g_clothPlaybackGate.Holding(1u,s_clothRequestGeneration))return true;
  }
  return false;
}
static std::string MmdSquadClothPreparationStatus() {
  if(!g_squad.active)return {};
  std::string failed,waiting;
  for(unsigned n=0;n<4;++n)if(g_squad.actors[n]) {
    ClothActorScope scope(n+1);
    const auto state=g_clothPlaybackGate.StateFor(1u,s_clothRequestGeneration);
    const bool failure=state==eiem_playback::Preparation::Failed;
    if(!failure&&state!=eiem_playback::Preparation::Waiting&&state!=eiem_playback::Preparation::Prepared)continue;
    auto &list=failure?failed:waiting;
    if(!list.empty())list+=u8"、";
    list+=std::to_string(n+1);
  }
  if(!failed.empty())return u8"第 "+failed+u8" 位队员衣物物理增强准备失败，全队播放尚未开始。请停止后重试，或在“物理”中关闭“全队衣物物理增强”。";
  if(!waiting.empty())return u8"正在等待第 "+waiting+u8" 位队员的衣物物理就绪，全队时间轴暂时保持。";
  return {};
}
static void MmdSquadSyncAudio() {
  if(g_mmdOfflineRecording)return;
  try {g_mmd.audio.sync(g_squad.timeline,g_squad.active,g_mmd.musicEnabled,g_mmd.musicOffset,g_mmd.musicVolume);}
  catch(const std::exception &e) {g_mmd.audio.close();g_mmd.musicError=e.what();g_mmd.musicEnabled=false;}
}

// Only used while preparing a rig on the game thread, under g_poseMutex.
// Restore every editor cache even if calibration or allocation throws.
struct MmdSquadRigScope {
  void *animator=g_charAnimator,*component=g_charAnimComp;
  BoneHandle human[kHumanBoneCount];
  Quat restRot[kHumanBoneCount];Vec3 restPos[kHumanBoneCount];
  int count=s_humanBoneCount,revision=s_bonesRev;
  bool rest=s_restCaptured;
  std::vector<AllBone> bones;
  explicit MmdSquadRigScope(const poser_squad::Member &member) {
    memcpy(human,s_humanBones,sizeof(human));memcpy(restRot,s_restRot,sizeof(restRot));memcpy(restPos,s_restPos,sizeof(restPos));
    bones.swap(s_allBones);g_charAnimator=member.animator;g_charAnimComp=member.component;
    s_humanBoneCount=0;s_restCaptured=false;
  }
  ~MmdSquadRigScope() {
    g_charAnimator=animator;g_charAnimComp=component;s_allBones.swap(bones);
    memcpy(s_humanBones,human,sizeof(human));memcpy(s_restRot,restRot,sizeof(restRot));memcpy(s_restPos,restPos,sizeof(restPos));
    s_humanBoneCount=count;s_bonesRev=revision;s_restCaptured=rest;
  }
};
static mmd::SquadIdentity MmdSquadIdentity(const poser_squad::Snapshot &roster) {
  mmd::SquadIdentity id;id.squad=reinterpret_cast<uintptr_t>(roster.squad);
  for(int i=0;i<4;++i) {
    id.entities[i]=reinterpret_cast<uintptr_t>(roster.members[i].entity);
    id.animators[i]=reinterpret_cast<uintptr_t>(roster.members[i].animator);
    id.enabled[i]=g_squad.slots[i].enabled&&(g_squad.editing?
        (g_squad.active?bool(g_squad.actors[i]):roster.members[i].entity!=nullptr):g_squad.slots[i].content());
  }
  return id;
}
static bool MmdSquadAcceptPendingRoster(const mmd::SquadIdentity &identity) {
  auto &s=g_squad;
  if(s.pendingRoster.squad) {
    bool same=s.pendingRoster.squad==identity.squad;
    for(int n=0;n<4;++n)if(s.pendingRoster.enabled[n])same&=s.pendingRoster.entities[n]==identity.entities[n];
    if(!same) {MmdSquadCancelStart();s.status=u8"小队成员或顺序再次改变，请为新队伍点击播放";return false;}
  } else {
    // Members can exist before their models. Bind the waiting request to the
    // fresh roster, so a second team change with the same leader cannot reuse it.
    bool complete=identity.squad!=0;
    for(int n=0;n<4;++n)if(identity.enabled[n]&&!identity.entities[n])complete=false;
    if(complete)s.pendingRoster=identity;
  }
  return true;
}
static void MmdSquadRetain(MmdSession &session,void *object) {
  if(!object)return;
  if(!il2cpp_gchandle_new || !il2cpp_gchandle_free)throw std::runtime_error(u8"无法保留角色句柄，未开始多人播放");
  uint32_t h=il2cpp_gchandle_new(object,false);
  if(!h)throw std::runtime_error(u8"角色句柄保留失败");
  session.references->handles.push_back(h);
}
static bool MmdSquadWorldPose(void *root,Vec3 position,Quat rotation) {
  __try {
    if(!UnityObjAlive(root)||!g_transform_set_position||!g_transform_set_rotation)return false;
    void *p[]={&position},*q[]={&rotation};
    Invoke(g_transform_set_position,root,p);Invoke(g_transform_set_rotation,root,q);return true;
  } __except(1) {return false;}
}
static void MmdSquadCollectWriters(MmdSquadActor &actor) {
  // Use exact known writer classes; leave hair, cloth and tail simulation on.
  std::set<void *> writers{actor.member.animator,actor.member.component};
  void *compType=g_componentClass?il2cpp_class_get_type(g_componentClass):nullptr;
  void *type=compType?il2cpp_type_get_object(compType):nullptr;
  if(type)for(const auto &bone:actor.bones) {
    void *go=Invoke(g_component_get_gameObject,bone.transform);
    void *args[]={type};void *array=go?Invoke(g_gameObject_GetComponents,go,args):nullptr;
    for(int n=0;n<MmdArrayLength(array);++n) {
      void *c=MmdArrayObject(array,n);if(!c)continue;
      void *cls=il2cpp_object_get_class(c);
      const char *name=cls?il2cpp_class_get_name(cls):nullptr;
      if(name && (!strcmp(name,"BipedIK")||!strcmp(name,"GrounderBipedIK")||
          !strcmp(name,"LookAtComponent")||!strcmp(name,"TransformFollowDamper")||!strcmp(name,"AnimatorMono"))) writers.insert(c);
    }
  }
  for(auto component:writers)if(LiveBehaviour(component)) {
    bool enabled=false;if(!ReadBehaviourEnabled(component,enabled))throw std::runtime_error(u8"无法读取角色动画状态");
    MmdSquadRetain(actor.saved,component);actor.saved.components.push_back({component,enabled});
  }
  bool animatorCaptured=false;
  for(const auto &component:actor.saved.components)animatorCaptured|=component.component==actor.member.animator;
  if(!animatorCaptured)throw std::runtime_error(u8"无法保存队员的动画开关状态，未开始多人准备");
}
static void MmdSquadFaceMap(MmdSquadActor &actor,const mmd::MotionClip &clip) {
  const auto key=character_face::ModelKey(actor.profile.model);
  if(!actor.faceProfile)for(auto &profile:g_mmd.faceLibrary) if(profile->key==key) {actor.faceProfile=profile;break;}
  const auto catalog=SMCManualCatalog();
  for(const auto &track:clip.morphs)actor.morphs[track.first]=mmd_face_bindings::Resolve(
      track.first,actor.faceProfile.get(),catalog,g_mmd.faceSavedMappings,g_mmd.faceSavedNativeMappings);
}
static void MmdSquadCapture(int slot,const poser_squad::Member &member) {
  auto &s=g_squad;auto &ptr=s.actors[slot];ptr=std::make_unique<MmdSquadActor>();auto &a=*ptr;
  a.member=member;auto &saved=a.saved;saved.animator=member.animator;saved.root=SafeGetComponentTransform(member.animator);
  if(!UnityObjAlive(saved.root))throw std::runtime_error(u8"队员模型尚未就绪");
  saved.references=std::make_shared<GripReferences>();
  MmdSquadRetain(saved,member.entity);MmdSquadRetain(saved,member.animator);MmdSquadRetain(saved,saved.root);
  saved.rootPos=GetBoneLocalPos(saved.root);saved.rootRot=GetBoneLocalRot(saved.root);
  {
    MmdSquadRigScope view(member);RebuildAllBones();
    a.bones=s_allBones;
  }
  for(const auto &bone:a.bones) {
    MmdSquadRetain(saved,bone.transform);
    saved.transforms.push_back({bone.transform,GetBoneLocalPos(bone.transform),GetBoneLocalRot(bone.transform)});
  }
  MmdSquadCollectWriters(a);
}
static void MmdSquadSyncHumanMapping(MmdSquadActor &a) {
  MmdSyncSessionHumanBoneMap(a.saved, a.bones);
}
// Snapshot every participant before changing anything; arm restoration before
// the first disable so even a partial freeze is rolled back by MmdSquadStop.
static void MmdSquadFreezeCaptured() {
  for(auto &ptr:g_squad.actors)if(ptr) {
    auto &a=*ptr;a.saved.active=true;a.saved.bodyOwned=true;
    for(const auto &component:a.saved.components) {
      WriteBehaviourEnabled(component.component,false);bool enabled=true;
      if(!ReadBehaviourEnabled(component.component,enabled)||enabled)throw std::runtime_error(u8"无法冻结队员动画，已取消多人准备");
    }
    MmdHideSessionProps(a.saved,true);
    if(a.member.animator==g_charAnimator) {
      MmdSquadSyncHumanMapping(a);
      for(size_t j=0;j<a.saved.transforms.size()&&j<a.saved.humanBoneForAll.size();++j) {
        int h=a.saved.humanBoneForAll[j];
        if(h>=0&&h<s_humanBoneCount&&s_humanBones[h].transform==a.saved.transforms[j].transform) {
          s_humanBones[h].localPos=a.saved.transforms[j].pos;
          s_humanBones[h].localRot=a.saved.transforms[j].rot;
        }
      }
      if(a.saved.rootHumanBone>=0&&a.saved.rootHumanBone<s_humanBoneCount&&
         s_humanBones[a.saved.rootHumanBone].transform==a.saved.root) {
        s_humanBones[a.saved.rootHumanBone].localPos=a.saved.rootPos;
        s_humanBones[a.saved.rootHumanBone].localRot=a.saved.rootRot;
      }
    }
  }
}
static void MmdSquadLoadActorCalibration(int slot) {
  auto &s=g_squad;auto &a=*s.actors[slot];
  // Calibration loading is permitted only after the entire participating group
  // is frozen, never interleaved with snapshotting a later teammate.
  for(const auto &ptr:s.actors)if(ptr) {
    if(!ptr->saved.active)throw std::runtime_error(u8"小队尚未完成冻结");
    for(const auto &component:ptr->saved.components) {
      bool enabled=true;
      if(!ReadBehaviourEnabled(component.component,enabled)||enabled)throw std::runtime_error(u8"队员动画未保持冻结，已取消多人准备");
    }
  }
  {
    MmdSquadRigScope view(a.member);s_allBones=a.bones;RebuildHumanBones();
    a.profile=MmdCurrentProfile();
    bool automatic=!s.slots[slot].body()||MmdBindCalibration(a.profile);
    if(!automatic&&!MmdLoadCalibration(a.profile)) {
      s.slots[slot].calibrated=false;s.slots[slot].calibration=u8"Avatar 不完整且缺少备用校准";
      throw std::runtime_error(u8"第 "+std::to_string(slot+1)+u8" 位无法自动适配；请切到该角色，在单人面板完成备用 T 姿校准。");
    }
  }
  if(!s.slots[slot].edited&&!s.slots[slot].clip.bones.empty())a.thumbStatus=MmdPrepareThumbs(a.profile,g_mmd.adaptation.characterThumbs);
  if(s.slots[slot].edited) {
    std::vector<std::string> names;std::vector<int> parents;
    for(const auto &b:a.bones){names.push_back(b.name);parents.push_back(b.parentIdx);}
    a.editedBoneMap=s.slots[slot].edited->bindSkeleton(a.profile.model,names,parents);
    a.editedEyes.bind(s.rig,s.slots[slot].clip,a.profile,mmd::AdaptedRoles(g_mmd.adaptation),g_mmd.adaptation.tracks);
    if(std::any_of(s.slots[slot].edited->frames.front().bones.begin(),s.slots[slot].edited->frames.front().bones.end(),[](const auto &b){return b.hasScale;})&&
       (!g_transform_get_localScale||!g_transform_set_localScale))throw std::runtime_error(u8"骨骼缩放接口不可用");
  }
  a.mapper.bind(s.rig,s.slots[slot].clip,a.profile,mmd::AdaptedRoles(g_mmd.adaptation),g_mmd.adaptation.tracks);
  if(!a.thumbStatus.empty())Log("[MMD-THUMB] slot=%d %s",slot+1,a.thumbStatus.c_str());
  Log("[MMD-SQUAD] slot=%d arm_twist_channels=%zu/4 native_fingers=%zu/30",slot+1,a.mapper.armTwistChannels(),a.mapper.nativeFingerCount());
  a.scale=(s.autoScale?a.mapper.suggestedScale:s.scale)*s.slots[slot].scale;
  for(const auto &c:a.saved.components) {
    void *cls=il2cpp_object_get_class(c.component);
    const auto name=cls?il2cpp_class_get_name(cls):nullptr;
    if(name&&!strcmp(name,"GrounderBipedIK")){mmd_terrain::Configure(a.saved.terrain,c.component);break;}
  }
  a.editorFace=a.member.animator==g_charAnimator;
  if(a.editorFace) a.face={&s_editorSMC,[](SMCActorState*){}};
  else {
    a.face=std::make_shared<SMCActorState>();a.face->actor=a.member.animator;a.face->root=a.saved.root;a.face->bones=a.bones;
    a.face->revision=slot+1;
  }
  MmdSquadFaceMap(a,s.slots[slot].clip);
  {SMCActorScope face(a.face.get());SMCFaceSelectProfile(a.faceProfile,a.profile.model);if(!s.editing)SMCMotionNeutral(a.member.animator);}
  s.slots[slot].calibrated=true;s.slots[slot].calibration=s.slots[slot].clip.bones.empty()?u8"此动作无需身体校准":
      a.profile.fingerprint.find("avatar1-")==0?u8"Avatar 自动适配完成":u8"已读取保存的备用校准";
  s.slots[slot].status=u8"骨架与校准就绪";
  if(poser_secondary::enabled&&s.slots[slot].body())
    poser_secondary::Prepare(a.saved.secondary,a.saved.animator,poser_secondary::ModelKey(a.profile.model),a.bones,a.saved.transforms,MmdNow());
}
static void MmdSquadStop() {
  first_person::ClearPlayback();
  auto &s=g_squad;MmdSquadCancelStart();s.stopRequested=false;s.timeline.stop();
  const bool occupied=s.active;s.active=false;
  if(s.editing)g_blenderEditing=false;
  s.editing=false;s.previewReady=false;
  s.cameraOwner=nullptr;s.cameraReferences.reset();
  // Unregister first: no future callback may select a retiring face context.
  s_squadSMC.fill(nullptr);
  s_editorSquadFrozen=false;
  for(unsigned n=1;n<ClothActorCount;++n) {
    if(!s_ClothActorRequest.TryAt(n))continue;
    ClothActorScope scope(n);ClothRequestPlayback(false);
  }
  for(auto &ptr:s.actors)if(ptr) {
    auto &a=*ptr;bool alive=!RuntimeClosing()&&UnityObjAlive(a.saved.animator)&&UnityObjAlive(a.saved.root);
    MmdReleaseVisibility(a.saved);
    if(a.face) {
      SMCActorScope scope(a.face.get());SMCMotionPublish({});
      poser_gaze::Release(false,nullptr,SMCGazeContext());
      if(a.editorFace) {
        if(!RuntimeClosing())SMCMotionConsume();
        if(!g_frozen)SMCAutomation().release(alive);
      } else {
        ResetSMCState(alive);FreeGripHandle(a.face->retainedCore);a.face->retainedCore=0;
      }
    }
    if(alive&&!RuntimeClosing()&&a.saved.active) {
      for(const auto &bone:a.saved.transforms)MmdRestoreTransform(bone);
      MmdRawPose(a.saved.root,a.saved.rootPos,a.saved.rootRot);
      if(a.member.animator==g_charAnimator)CapturePoseSnapshot();
      poser_secondary::Stop(a.saved.secondary,true,false);
      for(const auto &component:a.saved.components)MmdEnable(component.component,component.enabled);
      for(const auto &prop:a.saved.props)MmdSetActive(prop.object,prop.active);
    }
    if(a.saved.active&&a.member.animator==g_charAnimator) {
      for(int n=0;n<s_humanBoneCount;++n)for(const auto &bone:a.saved.transforms)
        if(s_humanBones[n].transform==bone.transform) {
          s_humanBones[n].localPos=bone.pos;s_humanBones[n].localRot=bone.rot;break;
        }
    }
    poser_secondary::Stop(a.saved.secondary,false,false);
    ptr.reset();
  }
  if(occupied) {
    g_mmd.audio.close();mmd_camera::Stop();InterlockedExchange(&g_mmdOwnsPose,0);
    s.status=u8"已停止，四名队员分别恢复播放前状态";
  }
}
static void MmdSquadCharacterChanging(void *nextEntity) {
  auto &s=g_squad;const auto request=s.pending;const auto roster=s.pendingRoster;
  const auto target=s.pendingEntity;const auto deadline=s.pendingDeadline;
  const bool keep=!s.active&&request.active&&target&&target==nextEntity&&MmdNow()<deadline;
  MmdSquadStop();s.refresh=true;
  if(keep) {s.pending=request;s.pendingRoster=roster;s.pendingEntity=target;s.pendingDeadline=deadline;}
}
static void MmdSquadRefresh() {
  auto &s=g_squad;if(s.refresh)for(auto &slot:s.slots)slot.calibrationAnimator=nullptr;
  s.roster=poser_squad::Read();s.refresh=false;s.nextRefresh=MmdNow()+1;
  for(int i=0;i<4;++i) {
    auto &slot=s.slots[i];char name[160]{};
    if(s.roster.members[i].animator) {
      void *root=SafeGetComponentTransform(s.roster.members[i].animator);GetBoneName(root,name,sizeof(name));
    }
    slot.member=name[0]?name:(s.roster.valid&&i>=s.roster.count?u8"空位":u8"模型未就绪");
    if(slot.calibrationAnimator!=s.roster.members[i].animator) {
      slot.calibrated=false;slot.calibration=u8"正在读取此角色的已保存校准";
    }
    if(!s.roster.members[i].animator) {
      slot.calibrationAnimator=nullptr;slot.calibrated=false;slot.calibration=u8"等待角色模型";
    }
  }
}
static void MmdSquadPollCalibrations() {
  auto &s=g_squad;
  if(!s.show||s.active||!s.roster.valid||g_mmd.session.active||g_mmd.preview)return;
  // One actor per game frame. Avatar metadata requires no pose writes or
  // manual switching. Saved manual profiles remain an optional fallback.
  static unsigned next=0;
  for(int attempt=0;attempt<4;++attempt) {
    const int i=int(next++%4);
    auto &slot=s.slots[i];auto member=s.roster.members[i];
    if(!member.animator||!UnityObjAlive(member.animator))continue;
    if(slot.calibrationAnimator==member.animator&&slot.calibrationSerial==s_mmdCalibrationSerial&&
        (slot.calibrated||MmdNow()<slot.nextCalibration))continue;
    slot.calibrationAnimator=member.animator;slot.calibrationSerial=s_mmdCalibrationSerial;
    slot.nextCalibration=MmdNow()+1.;
    try {
      MmdSquadRigScope view(member);RebuildAllBones();RebuildHumanBones();auto profile=MmdCurrentProfile();
      slot.calibrated=MmdBindCalibration(profile)||MmdLoadCalibration(profile);
      slot.calibration=slot.calibrated?u8"骨架自动适配 / 备用校准已就绪":u8"自动适配失败：请在单人面板完成备用 T 姿校准";
    } catch(...) {slot.calibrated=false;slot.calibration=u8"校准读取失败，请重新读取小队";}
    break;
  }
}
static void MmdSquadDuration() {
  std::array<double,4> seconds{};std::array<bool,4> enabled{};
  for(int i=0;i<4;++i) {
    enabled[i]=g_squad.slots[i].enabled;
    // Camera tracks belong to the shared camera, not an individual dancer.
    seconds[i]=g_squad.slots[i].edited?(std::max)(g_squad.slots[i].edited->duration(),g_squad.slots[i].clip.modelDuration()):g_squad.slots[i].clip.modelDuration();
  }
  auto &keys=MmdCameraKeys();g_squad.timeline.duration=mmd::SquadDuration(seconds,enabled,
    g_mmd.cameraSettings.enabled?mmd::CameraDuration(keys,g_mmd.cameraSettings):0);
  if(g_mmd.cameraSettings.enabled&&g_mmd.editedCamera)g_squad.timeline.duration=(std::max)(g_squad.timeline.duration,g_mmd.editedCamera->duration()+g_mmd.cameraSettings.timeOffset);
}
static bool MmdSquadStart(bool editing=false) {
  SMCClearBindingPreview();
  auto &s=g_squad;
  if(s.loading||g_mmd.loading||g_mmd.preview||g_mmd.session.active) {MmdSquadCancelStart();s.status=u8"请先完成导入或停止单人播放 / 校准";return false;}
  MmdSquadQueueStart();if(!MmdSquadPendingValid())return false;
  if(!ClothOnMainThread()) {s.status=u8"等待游戏线程开始多人播放";return false;}
  if(s.active) {s.timeline.play(MmdNow());return true;}
  s.editing=editing;
  if(s_cloth.active||s_cloth.releasing) {ClothRequestPlayback(false);s.status=u8"等待单人衣物增强恢复";return false;}
  if(ClothSquadRestoring()) {s.status=u8"等待队员衣物恢复完成";return false;}
  MmdSquadRefresh();
  if(!s.roster.valid) {s.status=poser_squad::status;return false;}
  if(!MmdCharacterReady()) {s.status=u8"等待操控角色骨架，加载完成后开始多人播放";return false;}
  auto identity=MmdSquadIdentity(s.roster);std::set<uintptr_t> unique;int count=0;
  bool originInSquad=false;for(const auto &m:s.roster.members)originInSquad|=m.entity==g_mainCharEntity&&m.animator==g_charAnimator;
  if(!originInSquad) {s.status=u8"等待当前编队与操控角色同步";return false;}
  if(!MmdSquadAcceptPendingRoster(identity))return false;
  for(int n=0;n<4;++n)if(identity.enabled[n]) {
    if(!identity.entities[n]||!identity.animators[n]||!unique.insert(identity.animators[n]).second) {
      s.status=u8"等待第 "+std::to_string(n+1)+u8" 位模型就绪；也可停止后取消该位置。";return false;
    }
    ++count;
  }
  if(!count) {MmdSquadCancelStart();s.status=u8"请给至少一个小队位置选择动作";return false;}
  s.pendingRoster=identity;
  try {
    MmdCancelStart();
    s.rig=g_mmd.rig;s.identity=identity;
    for(int n=0;n<4;++n)if(identity.enabled[n])MmdSquadCapture(n,s.roster.members[n]);
    MmdSquadPrepareCloth();
    MmdSquadFreezeCaptured();
    for(int n=0;n<4;++n)if(s.actors[n])MmdSquadLoadActorCalibration(n);
    for(unsigned n=0;n<4;++n)if(s.actors[n]) {
      ClothActorScope scope(n+1);
      const float height=mmd::CameraTargetHeight(s.actors[n]->profile);
      s_clothCharacterHeight=std::isfinite(height)&&height>.1f&&height<5.f?height:1.245f;
    }
    // The controlled character is the origin even when its slot is disabled.
    mmd::RetargetProfile originProfile;bool foundOrigin=false;
    for(auto &actor:s.actors)if(actor&&actor->member.animator==g_charAnimator) {originProfile=actor->profile;foundOrigin=true;break;}
    if(!foundOrigin) {
      originProfile=MmdCurrentProfile();
      if(!MmdBindCalibration(originProfile)&&!MmdLoadCalibration(originProfile))throw std::runtime_error(u8"作为共同原点的当前角色尚未校准，请先手动 T 姿校准并确认保存");
    }
    mmd::Retargeter originMapper;originMapper.bind(s.rig,g_mmd.clip,originProfile,mmd::AdaptedRoles(g_mmd.adaptation),g_mmd.adaptation.tracks);
    void *origin=GetCharRootTransform();s.anchor={GetBoneWorldPos(origin),NormQ(GetBoneWorldRot(origin)*originMapper.sourceBasis())};
    s.cameraOwner=g_charAnimator;s.cameraHeight=mmd::CameraTargetHeight(originProfile);
    s.cameraReferences=std::make_shared<GripReferences>();
    uint32_t cameraOwnerRef=il2cpp_gchandle_new?il2cpp_gchandle_new(s.cameraOwner,false):0;
    if(!cameraOwnerRef)throw std::runtime_error(u8"无法保留多人镜头的起点角色");
    s.cameraReferences->handles.push_back(cameraOwnerRef);
    for(int n=0;n<4;++n)if(s.actors[n]) {
      auto &a=*s.actors[n];
      if(a.editorFace)s_editorSquadFrozen=true;
      s_squadSMC[n]=a.face.get();
    }
    s.active=true;s.cameraSession=++mmd_camera::nextSession;InterlockedExchange(&g_mmdOwnsPose,1);
    MmdSquadDuration();s.timeline.holdClock(MmdSquadClothHolding(),MmdNow());s.timeline.play(MmdNow());s.status=u8"多人播放中，共用操控角色的起始原点";
    Log("[MMD-SQUAD] started members=%d squad=%p origin=(%.3f %.3f %.3f)",count,s.roster.squad,s.anchor.origin.x,s.anchor.origin.y,s.anchor.origin.z);
    return true;
  } catch(const std::exception &e) {MmdSquadStop();s.status=e.what();return false;}
}
static void MmdSquadSampleActor(int index, double frame) {
  auto &s = g_squad;
  if (index < 0 || index >= 4 || !s.actors[index]) return;
  auto &a = *s.actors[index];
  const auto settings = MmdMotionSettings(index + 1);
  const auto &slot=s.slots[index];
  const bool preview=s.editing&&s.previewReady;
  if(!slot.edited&&!preview) {
    if(a.nativeSample)a.mapper.bind(s.rig,slot.clip,a.profile,mmd::AdaptedRoles(g_mmd.adaptation),g_mmd.adaptation.tracks);
    a.nativeSample=false;a.mapper.sample(frame,a.scale,false,0,s.ikMode,settings.amplitude,settings.motion,slot.mirrorMotion);return;
  }
  a.nativeSample=true;
  if(!preview)a.sample=slot.edited->sample(frame/30.);
  const auto &sample=preview?s.previewFrames[index]:a.sample;
  if(a.playbackProfile.bones.size()!=a.profile.bones.size()||
     a.playbackProfile.fingerprint.empty()||
     a.playbackProfile.fingerprint!=a.profile.fingerprint||
     a.playbackProfile.model!=a.profile.model) {
    a.playbackProfile=a.profile;
  } else {
    a.playbackProfile.roles=a.profile.roles;
    a.playbackProfile.thumbSourcePalm=a.profile.thumbSourcePalm;
    a.playbackProfile.thumbSourcePalmValid=a.profile.thumbSourcePalmValid;
    for(size_t i=0;i<a.profile.bones.size();++i) {
      auto &dst=a.playbackProfile.bones[i];
      const auto &src=a.profile.bones[i];
      dst.parent=src.parent;dst.role=src.role;dst.calibrated=src.calibrated;
      dst.localPos=src.localPos;dst.localRot=src.localRot;dst.localScale=src.localScale;
      dst.restPos=src.restPos;dst.restRot=src.restRot;dst.restMatrix=src.restMatrix;
    }
  }
  a.nativeScaleTracks.assign(a.profile.bones.size(),false);
  std::vector<Quat> rotations;rotations.reserve(a.profile.bones.size());
  std::vector<bool> writes(a.bones.size(),false);
  for(const auto &b:a.profile.bones)rotations.push_back(b.localRot);
  for(const auto &b:sample.bones) {
    int i=preview?b.index:(b.index<int(a.editedBoneMap.size())?a.editedBoneMap[b.index]:-1);
    if(i<0||i>=int(writes.size()))continue;
    writes[i]=true;rotations[i]=b.rotation;a.playbackProfile.bones[i].localPos=b.position;
    if(b.hasScale){a.playbackProfile.bones[i].localScale=b.scale;a.nativeScaleTracks[i]=true;}
  }
  Quat basis=a.mapper.sourceBasis();
  Vec3 root=Conj(sample.hasAnchor?sample.anchor:Quat{})*sample.root;
  if(!preview) {
    root=root*slot.scale;
    if(slot.mirrorMotion)root=mmd::MirrorX(root);
  }
  a.editedEyes.compose(a.profile,a.playbackProfile,rotations,writes,basis,a.nativeScaleTracks,
                       !preview&&slot.mirrorMotion,preview,frame,s.ikMode);
  a.mapper.sampleNative(a.playbackProfile,rotations,writes,root,basis,
      preview?mmd::MotionAmplitude{}:settings.amplitude,preview?mmd::MotionCalibration{}:settings.motion);
  a.mapper.output.rootOffset=basis*a.mapper.output.rootOffset;
}
static mmd::SquadAnchor::Placement MmdSquadPlacement(int index) {
  auto &s=g_squad;auto &a=*s.actors[index];const auto &slot=s.slots[index];
  if(s.editing&&s.previewReady) {
    const auto &f=s.previewFrames[index];Quat basis=NormQ(s.anchor.basis*Conj(f.hasAnchor?f.anchor:Quat{}));
    return {s.anchor.origin+basis*f.root,f.hasRootRotation?NormQ(basis*f.rootRotation):GetBoneWorldRot(a.saved.root)};
  }
  auto placement=s.anchor.place(a.mapper.sourceBasis(),a.mapper.output.rootOffset,slot.offset,slot.yaw,s.inPlace,s.height+slot.height);
  if(slot.edited&&a.sample.hasRootRotation) {
    auto local=NormQ(Conj(a.sample.hasAnchor?a.sample.anchor:Quat{})*a.sample.rootRotation);
    if(slot.mirrorMotion)local=mmd::MirrorX(local);
    placement.rotation=NormQ(s.anchor.basis*Quat::FromEulerDeg({0,slot.yaw,0})*local);
  }
  return placement;
}
static void MmdSquadScale(MmdSquadActor &a,int index,Vec3 scale) {
  if(index<0||index>=int(a.saved.transforms.size())||index>=int(a.bones.size()))return;
  auto &b=a.saved.transforms[index];
  if(b.transform!=a.bones[index].transform||!UnityObjAlive(b.transform)||!g_transform_get_localScale||!g_transform_set_localScale)return;
  if(!b.scaleOwned){b.scale=MmdLocalScale(b.transform);b.scaleOwned=true;}
  mmd_camera::Write(g_transform_set_localScale,b.transform,scale);
}
static void MmdSquadApply() {
  auto &s=g_squad;if(!s.active)return;
  const double frame=s.timeline.seconds*30.;
  bool blocked=false;
  // Prepare every participant, even when an earlier member is still waiting.
  // No member receives a motion pose until all participating cloth is ready.
  for(unsigned n=0;n<4;++n)if(s.actors[n]) {
    auto &a=*s.actors[n];
    if(!UnityObjAlive(a.saved.animator)||!UnityObjAlive(a.saved.root)) {MmdSquadStop();s.status=u8"队员实例已失效，已停止全部动作";return;}
    for(const auto &bone:a.bones)if(!UnityObjAlive(bone.transform)) {MmdSquadStop();s.status=u8"队员骨架已变化，已停止全部动作";return;}
    ClothActorScope scope(n+1);
    blocked=ClothBlockFirstBodyPose("squad-preparation",MmdSquadClothMayAdjustAnchor)||blocked;
    MmdHideSessionProps(a.saved);
  }
  s.timeline.holdClock(MmdSquadClothHolding(),MmdNow());
  if(blocked) {
    if(!s.editing)for(auto &a:s.actors)if(a&&a->face) {SMCActorScope scope(a->face.get());SMCMotionNeutral(a->member.animator);}
    MmdSquadSyncAudio();return;
  }
  for(int n=0;n<4;++n)if(s.actors[n]) {
    auto &a=*s.actors[n];auto &slot=s.slots[n];
    if(!UnityObjAlive(a.saved.animator)||!UnityObjAlive(a.saved.root)) {MmdSquadStop();s.status=u8"队员实例已失效，已停止全部动作";return;}
    for(const auto &bone:a.bones)if(!UnityObjAlive(bone.transform)) {MmdSquadStop();s.status=u8"队员骨架已变化，已停止全部动作";return;}
    if(s.editing) MmdApplyVisibility(a.saved,s.previewFrames[n].visible,0);
    else MmdApplyVisibility(a.saved,slot.clip,frame);
    for(const auto &component:a.saved.components)MmdEnable(component.component,false);
    MmdSquadSampleActor(n,frame);
    auto &pose=a.mapper.output;
    auto placement=MmdSquadPlacement(n);
    auto base=s.anchor.place(a.mapper.sourceBasis(),{},slot.offset,slot.yaw,false,0);
    float ground=s.editing||!slot.body()?0:mmd_terrain::Apply(a.saved.terrain,s.terrain,slot.edited?a.playbackProfile:a.profile,pose,
      mmd::TRS(placement.position,placement.rotation),mmd::TRS(base.position,base.rotation),MmdSimulationNow(),s.timeline.seconds);
    placement.position.y+=ground;
    if(!MmdSquadWorldPose(a.saved.root,placement.position,placement.rotation)) {MmdSquadStop();s.status=u8"无法设置队员位置，已停止";return;}
    const bool isEditorActor=a.member.animator==g_charAnimator;
    if(isEditorActor&&(a.saved.humanBoneForAll.size()!=a.bones.size()||
                       a.saved.humanBoneMapRev!=s_bonesRev||
                       a.saved.humanBoneMapCount!=s_humanBoneCount))
      MmdSquadSyncHumanMapping(a);
    if(isEditorActor&&a.saved.rootHumanBone>=0&&a.saved.rootHumanBone<s_humanBoneCount&&
       s_humanBones[a.saved.rootHumanBone].transform==a.saved.root) {
      s_humanBones[a.saved.rootHumanBone].localPos=GetBoneLocalPos(a.saved.root);
      s_humanBones[a.saved.rootHumanBone].localRot=GetBoneLocalRot(a.saved.root);
    }
    const auto &posProfile=(slot.edited||s.editing)?a.playbackProfile:a.profile;
    for(size_t j=1;j<pose.write.size()&&j<a.bones.size();++j) {
      const int role=a.profile.bones[j].role;
      if(!pose.writeBone(j,role,a.saved.previousEyes))continue;
      const auto &pos=posProfile.bones[j].localPos;
      MmdRawPose(a.bones[j].transform,pos,pose.localRot[j]);
      if(isEditorActor&&j<a.saved.humanBoneForAll.size()) {
        int h=a.saved.humanBoneForAll[j];
        if(h>=0&&h<s_humanBoneCount&&s_humanBones[h].transform==a.bones[j].transform) {
          s_humanBones[h].localPos=pos;
          s_humanBones[h].localRot=pose.localRot[j];
        }
      }
    }
    a.saved.previousEyes=pose.eyeDriven;
    if(slot.edited||s.editing)for(size_t i=0;i<a.nativeScaleTracks.size();++i)if(a.nativeScaleTracks[i])
      MmdSquadScale(a,int(i),a.playbackProfile.bones[i].localScale);
    const auto &sample=(s.editing&&s.previewReady)?s.previewFrames[n]:a.sample;
    {SMCActorScope scope(a.face.get());
      if(a.faceGeneration!=s_faceGeneration||a.faceHierarchyReady!=s_faceHierarchy.ready||a.libraryCount!=g_mmd.faceLibrary.size()) {
        auto previous=a.faceProfile;const auto key=character_face::ModelKey(a.profile.model);
        float best=1e30f;a.faceProfile.reset();
        for(auto &profile:g_mmd.faceLibrary)if(profile->key==key) {
          if(!a.faceProfile)a.faceProfile=profile;
          if(s_faceHierarchy.ready) {
            auto binding=character_face::Bind(*profile,key,s_faceNodes,s_faceHierarchy);
            if(binding.ready&&binding.error<best) {best=binding.error;a.faceProfile=profile;}
          }
        }
        if(previous!=a.faceProfile){a.morphs.clear();MmdSquadFaceMap(a,slot.clip);}
        a.faceGeneration=s_faceGeneration;a.faceHierarchyReady=s_faceHierarchy.ready;a.libraryCount=g_mmd.faceLibrary.size();
      }
      SMCFaceSelectProfile(a.faceProfile,a.profile.model);
      SMCMotionFrame face;face.gazeCamera=poser_gaze::motionLock;face.gazeStrength=poser_gaze::motionStrength;face.active=true;face.animator=a.member.animator;face.generation=s_faceGeneration;
      face.profile=a.faceProfile;face.settings=g_mmd.faceSettings;
      if(s.editing)for(const auto &f:sample.faces)if(!a.morphs.count(f.first))a.morphs[f.first]=mmd_face_bindings::Resolve(f.first,a.faceProfile.get(),SMCManualCatalog(),g_mmd.faceSavedMappings,g_mmd.faceSavedNativeMappings);
      for(const auto &track:a.morphs) {
        const auto &map=track.second;
        float value=0;
        if(s.editing||(slot.edited&&slot.edited->hasFaces&&!slot.faceOverrides.count(track.first))) {
          auto f=sample.faces.find(track.first);if(f!=sample.faces.end())value=f->second;
        } else {auto f=slot.clip.morphs.find(track.first);if(f!=slot.clip.morphs.end())value=mmd::SampleMorph(f->second,frame);}
        mmd_face_bindings::Apply(map,value,face,[&](int id) {
          return a.faceProfile&&s_characterProfile==a.faceProfile&&s_characterBinding.ready&&
            s_characterBindingGeneration==s_faceGeneration&&id<int(s_characterBinding.usable.size())&&s_characterBinding.usable[id];
        });
      }
      for(int e=0;e<2;++e) {int j=a.profile.roles[21+e];if(j>=0&&pose.eyeDriven[e]) {
        face.eyeDriven[e]=true;face.eyes[e]=a.bones[j].transform;face.eyeRotation[e]=pose.localRot[j];
      }}
      if(!s.editing||!sample.preserveFace){SMCMotionPublish(face);SMCGazeTick(&face);}
      slot.status=SMCSectionReady()?u8"身体 / 表情已就绪":u8"身体已就绪，等待表情系统";
      if(a.saved.visibility.failed)slot.status+=u8"；模型显示开关未能应用，详情见日志";
    }
    MmdHideSessionProps(a.saved);
    {
      ClothActorScope scope(unsigned(n)+1);
      ClothService(true,MmdSquadClothMayAdjustAnchor,frame);
      ClothTurnSubmit(a.profile,a.bones,s.timeline.seconds,a.saved.terrain.epoch,
          (s.editing?s.previewPlaying:s.timeline.state==mmd::PlayState::Playing)&&!s.timeline.clockHeld,slot.body()||s.editing);
    }
    poser_secondary::Tick(a.saved.secondary,a.saved.animator,poser_secondary::ModelKey(a.profile.model),a.bones,a.saved.transforms,
        MmdSimulationNow(),s.timeline.seconds,a.saved.terrain.epoch,(s.editing?s.previewPlaying:s.timeline.state==mmd::PlayState::Playing)&&!s.timeline.clockHeld,slot.body()||s.editing);
  }
  const auto &keys=MmdCameraKeys();
  if(!s.editing&&g_mmd.cameraSettings.enabled&&(!keys.empty()||g_mmd.editedCamera)&&mmd_camera::ready) {
    const auto &settings=g_mmd.cameraSettings;
    Vec3 delta{},correction{0,s.height,0};void *follow=nullptr;float height=s.cameraHeight;
    const auto *target=s.cameraFollow>=0&&s.cameraFollow<4?s.actors[s.cameraFollow].get():nullptr;
    if(settings.origin==mmd::CameraOrigin::Follow && !target) {
      mmd_camera::Stop();s.status=u8"所选镜头跟随队员未参与，镜头已恢复；可切回固定起点";
    } else {
      // Fixed cameras also follow the selected dancer's environment lift.
      if(target)correction.y+=target->saved.terrain.rootOffset;
      if(settings.origin==mmd::CameraOrigin::Follow) {
        follow=target->member.animator;delta=GetBoneWorldPos(target->saved.root)-s.anchor.origin;
        height=mmd::CameraTargetHeight(target->profile);correction.y+=s.slots[s.cameraFollow].height;
      }
      auto camera=g_mmd.editedCamera?blender_bridge::PlaceCamera(g_mmd.editedCamera->sample(s.timeline.seconds-settings.timeOffset),settings,s.anchor.origin,s.anchor.basis,delta,correction):
        mmd::PlaceCamera(mmd::SampleCamera(keys,mmd::CameraFrame(s.timeline.seconds,settings),settings),settings,s.anchor.origin,s.anchor.basis,delta,s.scale,height,mmd::CameraSourceHeight(s.rig),correction);
      mmd_camera::Publish({true,s.cameraSession,s.cameraOwner,camera,follow,0,frame});
    }
  } else if(!s.editing)mmd_camera::Stop();
  s.timeline.holdClock(MmdSquadClothHolding(),MmdNow());
  MmdSquadSyncAudio();
}
static void MmdSquadLoad(int slot,bool append=false,std::filesystem::path path={}) {
  auto &s=g_squad;
  if(s.active||s.pending.active||s.loading||g_mmd.session.active||g_mmd.preview||g_mmd.loading||
     s_mmdClosing.load()||RuntimeClosing()||poser_close::Closing()||slot<0||slot>=4)return;
  s.loading=true;s.hotkeys=true;HWND owner=g_gameHwnd;
  try {s.loader=std::async(std::launch::async,[slot,append,path,owner] {
    MmdLoadResult result;result.kind=slot+(append?4:0);
    try {
      auto chosen=path;if(chosen.empty()) {
        wchar_t name[32768]{};OPENFILENAMEW file{};file.lStructSize=sizeof(file);file.hwndOwner=owner;
        file.lpstrFilter=append?L"VMD expressions\0*.vmd\0\0":L"Motion (VMD / Blender)\0*.vmd;*.epmotion\0\0";file.lpstrFile=name;file.nMaxFile=32768;
        file.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER|OFN_ENABLEHOOK;file.lpfnHook=MmdDialogHook;
        if(!GetOpenFileNameW(&file)) {s_mmdDialog.store(nullptr);if(CommDlgExtendedError())throw std::runtime_error("File dialog failed");result.cancelled=true;return result;}
        s_mmdDialog.store(nullptr);chosen=name;
      }
      result.file=mmd::Utf8(chosen.wstring());
      if(!append&&_wcsicmp(chosen.extension().c_str(),L".epmotion")==0) {
        if(std::filesystem::file_size(chosen)>256*1024*1024)throw std::runtime_error("Edited motion file is too large");
        std::ifstream stream(chosen);nlohmann::json data;stream>>data;
        auto clip=std::make_shared<blender_bridge::Clip>(blender_bridge::Clip::Parse(data));
        if(clip->cameraOnly)throw std::runtime_error(u8"请为队员选择动作文件，镜头请单独加载");
        result.edited=clip;
        for(const auto &f:clip->frames.front().faces)result.clip.morphs[f.first]={{0,0}};
        return result;
      }
      result.clip=mmd::ReadVmdFile(chosen);
      if(result.clip.bones.empty()&&result.clip.morphs.empty()&&result.clip.visibility.empty())throw std::runtime_error(u8"此文件没有身体 / 表情 / 模型显示轨道，镜头请单独选择");
      if(append) {bool eyes=false;for(const auto &track:result.clip.bones)eyes|=mmd::EyeBone(track.first);
        if(result.clip.morphs.empty()&&!eyes)throw std::runtime_error(u8"没有可追加的表情或眼神轨道");}
      result.clip.cameras.clear();mmd::Recount(result.clip);
    }catch(const std::exception &e){result.error=e.what();}
    return result;
  });} catch(const std::exception &e) {s.loading=false;s.status=e.what();}
}
static bool MmdSquadTick() {
  auto &s=g_squad;
  try {
    if(s.stopRequested&&ClothOnMainThread())MmdSquadStop();
    if(s.loading&&s.loader.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
      auto r=s.loader.get();s.loading=false;
      if(!r.cancelled) {
        if(!r.error.empty()) {s.status=r.error;Log("[MMD-SQUAD] load error slot=%d file=%s: %s",r.kind%4+1,r.file.c_str(),r.error.c_str());}
        else {auto &slot=s.slots[r.kind%4];if(r.kind>=4) {
            for(const auto &f:r.clip.morphs)slot.faceOverrides.insert(f.first);
            mmd::AppendFace(slot.clip,r.clip);
          } else {slot.clip=std::move(r.clip);slot.file=r.file;slot.edited=r.edited;slot.faceOverrides.clear();
            if(slot.edited){slot.offset={};slot.yaw=0;slot.scale=1;slot.height=0;}}
          slot.issueRevision=-1;
          slot.status=u8"动作已导入";s.status=u8"按小队位置分配完成，可播放或应用到四人";MmdSquadDuration();}
      }
    }
    if(ClothOnMainThread()) {
      if(!s.active&&(s.refresh||(s.show&&MmdNow()>=s.nextRefresh)))MmdSquadRefresh();
      if(!s.pending.active)MmdSquadPollCalibrations();
      if(s.pending.active) {auto request=s.pending;if(MmdSquadStart()) {
        request.apply(s.timeline,MmdNow());MmdSquadCancelStart();
      }}
      if(s.active) {
        auto current=poser_squad::Read();
        if(!current.valid||!s.identity.matches(MmdSquadIdentity(current))) {MmdSquadStop();s.status=u8"小队顺序或队员实例发生变化，已停止并恢复";return false;}
      }
    }
    if(!s.active)return false;
    if(!ClothOnMainThread())return true;
    s.timeline.holdClock(MmdSquadClothHolding(),MmdNow());
    s.timeline.tick(MmdNow());MmdSquadApply();return s.active;
  }catch(const std::exception &e){MmdSquadStop();s.status=e.what();return false;}
}
static void MmdSquadSeek(double seconds) {
  if(g_blenderEditing)return;
  auto &s=g_squad;
  if(!s.active) {MmdSquadQueueStart();s.pending.seek(seconds);s.hotkeys=true;return;}
  for(auto &actor:s.actors)if(actor)++actor->saved.terrain.epoch;
  s.pending.seek(seconds);
}
static bool MmdSquadCommand(int command) {
  auto &s=g_squad;
  if(g_blenderEditing||g_mmd.session.active||g_mmd.preview||s_mmdStartRequest.active)return false;
  if(!s.hotkeys&&!s.active&&!s.pending.active)return false;
  bool content=false;for(const auto &slot:s.slots)content|=slot.enabled&&slot.content();
  if(!s.active&&!s.pending.active&&!content) {s.hotkeys=false;return false;}
  if(command==2) {MmdSquadCancelStart();s.stopRequested=true;}
  else if(command==0) {s.hotkeys=true;MmdSquadQueueStart();s.pending.play();}
  else if(command==1) {if(s.pending.active)s.pending.pause();if(s.active)s.timeline.pause(MmdNow());}
  else if(command==3)MmdSquadSeek(0);
  return true;
}
static void MmdSquadCopyToAll(int source) {
  if(g_squad.active||g_squad.pending.active||g_squad.loading||source<0||source>=4)return;
  if(g_squad.slots[source].edited){g_squad.status=u8"Blender 动作对应特定角色，请按队员分别加载";return;}
  const auto clip=g_squad.slots[source].clip;const auto file=g_squad.slots[source].file;
  for(int n=0;n<4;++n) {g_squad.slots[n].clip=clip;g_squad.slots[n].file=file;g_squad.slots[n].edited.reset();g_squad.slots[n].faceOverrides.clear();g_squad.slots[n].issueRevision=-1;}
  MmdSquadDuration();g_squad.status=u8"同一动作已应用到小队第 1–4 位";
}
static void MmdSquadInstall() {
  g_mmdSquadBridge={[](){return g_squad.active;},MmdSquadStop,MmdSquadTick,MmdSquadCommand,
    [](){return g_squad.active||g_squad.pending.active||g_squad.loading;},
    [](){if(!g_squad.active&&!g_squad.pending.active)g_squad.hotkeys=false;},
    [](){return !g_mmd.session.active&&!g_mmd.preview&&!s_mmdStartRequest.active &&
      (g_squad.hotkeys||g_squad.active||g_squad.pending.active);},MmdSquadCharacterChanging};
}

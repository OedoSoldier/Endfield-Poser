// Endfield Poser 插件壳。
// 依赖: core/base.h, core/il2cpp_api.h, core/gui_overlay.h, config.h
// 负责：DLL 入口、Applepie 插件协议导出、IL2CPP 解析与 GUI 线程启动。
// 后续阶段的冻结/角色捕获/相机等通过 GameFrameTick() 接入（见 Task 2.1+）。

#include <cstdint>

#include "core/build_features.h"
#include "core/base.h"
#include "core/il2cpp_api.h"
#include "core/runtime_bootstrap.h"
#include "core/runtime_shutdown.h"
#include "core/gui_overlay.h"
#include "core/game_hooks.h"
#include "game/skeleton.h"
#include "game/accessory.h"
#include "game/freeze.h"
#include "game/char_state.h"
#include "game/morph.h"
#include "game/smc_morph.h"
#include "editor/selection.h"
#include "editor/rig_gizmo.h"
#include "editor/panel_bones.h"
#include "editor/ik_control.h"
#include "editor/panel_library.h"
#include "editor/panel_morph.h"
#include "editor/panel_mmd.h"
#include "editor/panel_mmd_squad.h"
#include "editor/panel_mmd_motion_calibration.h"
#include "editor/panel_agreement.h"
#include "game/secondary_body_runtime.h"
#include "config.h"
#include "game/cloth_init.h"
#include "game/frame_limit.h"
#include "game/clean_view.h"
#include "editor/panel_capture.h"
#include "editor/panel_recording.h"

// 手动刷新骨骼（面板按钮 / WebUI /api/refresh 共用）
// 面板里的「打开日志」：弹资源管理器并选中 poser_log.txt —— 让非技术用户
// 一步就能把日志拖给作者（路径：<游戏目录>\plugin\poser_log.txt）
static void OpenLogInExplorer() {
  const auto logPath = PoserFilePath(L"poser_log.txt");
  if (logPath.empty())
    return;
  const std::wstring args = L"/select,\"" + logPath + L"\"";
  Log("[POSER] open log folder: %s", RuntimePathUtf8(logPath).c_str());
  ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr,
                SW_SHOWNORMAL);
}

static void RefreshCharacterBones();
static void RequestToolClose();
static void ToolCloseMaintenance();
static std::atomic<bool> g_pluginEnabled{true};

#include "game/blender_bridge.h"
static void DrawBlenderSquadControls() {
  ImGui::TextWrapped("%s",poser_blender::status.c_str());
  ImGui::TextWrapped(u8"在 Blender 选择“小队（最多 4 人）”并连接；参与成员由本面板勾选，共用时间轴与镜头。每人动作、表情与修正层独立。");
  if(g_blenderEditing&&ImGui::Button(u8"断开 Blender 并恢复全队"))poser_blender::localCommand=3;
  ImGui::TextWrapped(u8"导出后，在“队员与动作 → 选择动作”分别加载各角色的 .epmotion；文件已包含站位，加载时将该位置的额外偏移归零。可混合使用 VMD 与 Blender 动作。");
  ImGui::BeginDisabled(poser_blender::loading||g_mmd.loading||g_mmd.session.active||MmdSquadBusy());
  if(ImGui::Button(u8"加载 Blender 镜头"))poser_blender::OpenEditedMotion(true);
  ImGui::EndDisabled();
  if(g_mmd.editedCamera)ImGui::TextWrapped("%s",g_mmd.editedCameraFile.c_str());
}
static void DrawBlenderControls() {
  ImGui::TextWrapped("%s",poser_blender::status.c_str());
  ImGui::TextWrapped(u8"在 Blender 的 Endfield 页签连接编辑。动作和镜头分别导出、分别加载，共用下方播放控制。");
  if(g_blenderEditing&&ImGui::Button(u8"断开 Blender 并恢复"))poser_blender::localCommand=3;
  ImGui::BeginDisabled(poser_blender::loading||g_mmd.loading||g_mmd.session.active||MmdSquadBusy());
  if(ImGui::Button(u8"加载 Blender 动作 / 表情"))poser_blender::OpenEditedMotion(false);
  ImGui::SameLine();if(ImGui::Button(u8"加载 Blender 镜头"))poser_blender::OpenEditedMotion(true);
  if(g_mmd.editedBody&&ImGui::Button(u8"移除 Blender 动作")) {
    g_mmd.editedBody.reset();g_mmd.editedBodyFile.clear();MmdUpdateDuration();
  }
  ImGui::EndDisabled();
  if(g_mmd.editedBody)ImGui::TextWrapped(u8"骨架：%s",g_mmd.editedBodyFile.c_str());
  if(g_mmd.editedCamera)ImGui::TextWrapped(u8"镜头：%s",g_mmd.editedCameraFile.c_str());
}

#include "core/web_server.h"

// ---- Applepie 插件协议（与 {EIEM}/src/applepie_mgr.h 一致）----
#define APPLEPIE_PLUGIN_API_VERSION 1
#ifdef APPLEPIE_PLUGIN_IMPL
  #define APPLEPIE_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
  #define APPLEPIE_PLUGIN_EXPORT extern "C" __declspec(dllimport)
#endif

struct AP_PluginInfo {
  int apiVersion;
  const char *id;
  const char *displayName;
  const char *description;
  const char *configFile;
  bool supportsHotDisable;
};
struct AP_HotkeyInfo {
  const char *name;
  const char *configKey;
  int currentVK;
};

static AP_PluginInfo g_info = {
    APPLEPIE_PLUGIN_API_VERSION, "poser", "Endfield Poser",
    "Game photography posing tool (FK/IK + morph keys + camera)",
    "plugin\\poser_config.txt", true};

APPLEPIE_PLUGIN_EXPORT AP_PluginInfo *AP_GetPluginInfo() { return &g_info; }
static std::mutex g_pluginLifecycleMutex;
static std::atomic<bool> g_pluginInitialized{false};
static std::atomic<bool> g_guiStartRequested{false};
static void TryStartEnabledGuiLocked() {
  if (!g_guiStartRequested.load(std::memory_order_acquire) ||
      !g_pluginInitialized.load(std::memory_order_acquire) ||
      !g_pluginEnabled.load(std::memory_order_acquire) ||
      RuntimeClosing() || poser_close::Closing())
    return;
  if (g_guiRunning.load(std::memory_order_acquire)) {
    g_guiStartRequested.store(false, std::memory_order_release);
    return;
  }
  if (!ReapStoppedGuiThreads())
    return;
  s_mmdClosing.store(false);
  poser_blender::closing.store(false);
  g_guiStartRequested.store(false, std::memory_order_release);
  StartGuiThread();
}
APPLEPIE_PLUGIN_EXPORT bool AP_PluginEnable() {
  std::lock_guard<std::mutex> lock(g_pluginLifecycleMutex);
  if (RuntimeClosing() || poser_close::Closing()) return false;
  g_pluginEnabled.store(true, std::memory_order_release);
  g_guiStartRequested.store(true, std::memory_order_release);
  TryStartEnabledGuiLocked();
  return true;
}
APPLEPIE_PLUGIN_EXPORT bool AP_PluginDisable() {
  std::lock_guard<std::mutex> lock(g_pluginLifecycleMutex);
  g_pluginEnabled.store(false, std::memory_order_release);
  g_guiStartRequested.store(false, std::memory_order_release);
  s_mmdClosing.store(true);
  poser_blender::closing.store(true);
  if (g_pluginInitialized.load(std::memory_order_acquire)) StopGuiThread();
  return true;
}
APPLEPIE_PLUGIN_EXPORT bool AP_ReloadConfig() { return !poser_close::Closing() && LoadPoserConfig(); }
APPLEPIE_PLUGIN_EXPORT int AP_GetHotkeys(AP_HotkeyInfo *out, int max) {
  if(poser_close::Closing())return 0;
  // 向管理器声明的热键：管理器面板会列出它们，并按其 configKey 写回 poser_config.txt
  // （改完由管理器调用 AP_ReloadConfig 生效）。
  // 截图热键不声明：插件内没有实现（截图走 tools/screenshot.ps1），
  // 免得管理器里出现一个按了没反应的键；实现好了再加回来。
  const int n = 7;
  if (max < n) return n;
  out[0] = {"Toggle Poser GUI", "gui_toggle_key", g_guiToggleVK};
  out[1] = {"Freeze / Unfreeze", "freeze_key", g_freezeVK};
  const char *labels[] = {"MMD Play", "MMD Pause", "MMD Stop", "MMD Reset"};
  for(int i=0;i<4;++i) out[2+i]={labels[i],k_mmdHotkeyKeys[i],g_mmdHotkeyVK[i]};
  out[6]={"Hide / Restore Game UI","clean_view_key",g_cleanViewVK};
  return n;
}
APPLEPIE_PLUGIN_EXPORT void AP_SetLanguage(const char *) {}

// ---- 光标状态：只读游戏状态（游戏自带 Alt 呼出光标），不再强行改写 ----

static int CursorLockState() {
  if (!g_cursor_get_lockState)
    return 0;
  __try {
    void *boxed = Invoke(g_cursor_get_lockState, nullptr);
    return boxed ? *(int *)((char *)boxed + 16) : 0;
  } __except (1) {
    return 0;
  }
}

// ---- 每帧更新（阶段 2+：冻结维持、骨骼列表维护、IK 写回、相机）----
static void PrepareCharacterHandoff(void *nextEntity=nullptr) {
  if(poser_close::Closing())return;
  // Called before replacing any current actor handle, including delayed
  // captures. Save cached values; never query the outgoing skeleton for them.
  void *oldAnimator = g_charAnimator;
  bool oldAlive = CharAnimatorAlive();
  MmdCharacterChanging(nextEntity);
  SaveCharStateOnSwitch();
  UnfreezeCharacter();
  ReleaseGripFor(oldAnimator);
  ResetFreezeWriters();
  ResetSMCState(oldAlive);
  g_curCharKey.clear();
  s_humanBoneCount = 0;
  s_allBones.clear();
  s_accessoryBones.clear();
  s_accessoryChains.clear();
  s_blendShapes.clear();
  s_restCaptured = false;
  ++s_bonesRev;
  SelectTransform(nullptr, nullptr);
  Log("[CHAR] outgoing actor released: %p", oldAnimator);
}
static void RebuildCapturedCharacter() {
  if (CharacterSwitchInProgress() || g_captureEntity != g_mainCharEntity) return;
  const bool changed = g_charChanged;
  g_charChanged = false;
  s_restCaptured = false;
  g_mmd.profileRevision = -1;
  g_mmd.profileAnimator = nullptr;
  SelectTransform(nullptr, nullptr);
  RebuildAllBones();
  RebuildHumanBones();
  RebuildAccessories();
  RebuildBlendShapes();
  ResetSMCState();
  if (s_humanBoneCount > 0) {
    CaptureRestPose();
    if (changed)
      RestoreCharStateOnSwitch();
    g_mmd.status = u8"角色骨架已就绪，可校准或播放已导入的动作";
    g_mmd.calibrationStatus = u8"当前角色待校准；播放时自动读取原生 Avatar 骨架";
  }
}
static void UpdateOverlayCursor() {
    // 光标完全交给游戏自己管：按 Alt 显示光标是游戏自带行为，插件不改它的
    // lockState/visible（强行改写会和系统按线程计数的 ShowCursor 状态打架，
    // 表现为"光标没了"）。我们只读取状态：lockState==None 视为光标可用，
    // 面板/关节才吃鼠标。
    {
      int lockNow = CursorLockState();
      g_cursorFreeNow = (lockNow == 0); // 0 = CursorLockMode.None
      // 系统光标被游戏隐藏时补一个软光标（Windows 的显示计数按线程算，指针压在
      // 游戏窗口上时可能画不出来）；游戏自己显示了就不重复画。
      bool osShown = false;
      __try {
        CURSORINFO ci;
        ci.cbSize = sizeof(ci);
        osShown = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0;
      } __except (1) {
      }
      ImGui::GetIO().MouseDrawCursor = g_cursorFreeNow && !osShown;
    }
}
static void PublishFirstPersonContext() {
  first_person::Context context;
  context.blocked=g_blenderEditing||g_mmd.preview;
  auto target=[](void *actor,const std::vector<AllBone> &bones,const mmd::RetargetProfile &profile,
      const std::shared_ptr<GripReferences> &refs) {
    first_person::Target out;out.actor=actor;out.references=refs;
    int index=profile.roles[Head];
    if(index>=0&&index<int(bones.size())) {
      out.head=bones[index].transform;out.oriented=first_person::HeadBasis(profile,out.headToView);
    } else if(actor==g_charAnimator) {
      for(int n=0;n<s_humanBoneCount;++n)if(s_humanBones[n].humanBone==Head){out.head=s_humanBones[n].transform;break;}
    }
    return out;
  };
  if(g_squad.active) {
    context.playback=context.squad=true;context.owner=g_squad.cameraOwner;context.session=g_squad.cameraSession;
    for(int i=0;i<4;++i)if(g_squad.actors[i]) {
      const auto &a=*g_squad.actors[i];context.targets[i]=target(a.member.animator,a.bones,a.profile,a.saved.references);
    }
  } else if(g_mmd.session.active&&!context.blocked) {
    const auto &s=g_mmd.session;context.playback=true;context.owner=s.animator;context.session=s.cameraSession;
    context.targets[0]=target(s.animator,s_allBones,g_mmd.profile,s.references);
  }
  first_person::PublishContext(context);
}
static void GameFrameTickBody() {
  if(poser_close::Closing())return;
  // Head-scale ownership belongs to the game camera thread. The fallback
  // worker must neither race it nor sample a temporarily hidden skeleton.
  if(first_person::headHolding.load()&&(!ClothOnMainThread()||!mmd_camera::RestoreFirstHead(false)))return;
  MmdVisibilityDrain();
  if (!poser_agreement::Allowed()) {
    TakeHotkeyFreeze();
    InterlockedExchange(&g_mmdHotkeyRequests, 0);
    return;
  }
  __try {
    if (CharacterSwitchInProgress()) return;
    ConsumeCapturedCharacter();
    if (g_charChanged)
      RebuildCapturedCharacter();
    if(poser_recording::busy) {
      const bool freeze=TakeHotkeyFreeze();const LONG keys=InterlockedExchange(&g_mmdHotkeyRequests,0);
      if(freeze||keys)poser_recording::Cancel();
      MaintainFreeze();
      return;
    }
    // 角色捕获自愈：SetMainCharacter hook 漏触发/时机错过时，
    // 周期性从 PlayerController 补捞当前角色（每 250ms 一次）。
    // 骨骼数为 0 也要补捞：角色切换/场景变化后 g_charAnimator 可能残留
    // 失效指针（非空），此时重建出来是 0 根骨，必须强制重新捕获。
    static ULONGLONG s_nextCapture = 0;
    // 周期确认当前 Animator 还活着：场景切换/换实例后旧对象会被 Destroy，
    // 此时指针非空但已失效，骨骼列表里全是死变换 —— 画面就是"骨架钉在原地"。
    // 侦测到就丢掉捕获，交给下面的补捞逻辑重新抓当前角色。
    static ULONGLONG s_nextAliveCheck = 0;
    static int s_deadStrikes = 0;
    if (GetTickCount64() >= s_nextAliveCheck) {
      s_nextAliveCheck = GetTickCount64() + 1000;
      bool animatorDead = g_charAnimator && !CharAnimatorAlive();
      bool bonesDead = !animatorDead && !CachedBonesAlive();
      if (animatorDead || bonesDead) {
        // 连续两次（约 2 秒）都判死才动手，避免场景加载瞬间的误判
        if (++s_deadStrikes >= 2) {
          s_deadStrikes = 0;
          Log("[POSER] capture invalid (%s) -> unfreeze + drop capture",
              animatorDead ? "animator destroyed" : "bone transforms destroyed");
          // 关键：**先解冻**。否则冻结时关掉的 Animator/IK/物理不会被还原，
          // 游戏侧的角色会一直僵在原地（而插件又已经抓不到它，无法自救）。
          PrepareCharacterHandoff();
          ReleaseAllGrips(); // 死实例的冻结 grip 也一起清掉，避免每帧去写死对象
          g_charAnimator = nullptr;
          g_mainCharEntity = nullptr;
          g_charAnimComp = nullptr;
          g_charChanged = false; // 死实例不需要保存状态，也别触发重建双消费
          s_humanBoneCount = 0;
          s_allBones.clear();
          ++s_bonesRev; // Invalidate dependent caches even without a new root.
          s_restCaptured = false;
          SelectTransform(nullptr, nullptr);
          s_nextCapture = 0;
        }
      } else {
        s_deadStrikes = 0;
      }
    }
    // Poll even when the previous actor is alive: a missed hook must not leave
    // us editing a background character. Retry delayed Animator construction.
    ULONGLONG captureNow = GetTickCount64();
    if (captureNow >= s_nextCapture) {
      s_nextCapture = captureNow + 250;
      TryCaptureFromPlayerController();
      if (!g_charChanged && s_humanBoneCount == 0 && CharAnimatorAlive())
        g_charChanged = true;
    }
    if (g_charChanged)
      RebuildCapturedCharacter();
    // 冻结热键（默认 P）：面板按钮万一点不到时的可靠通道（隐藏面板时也生效）。
    // 边沿检测在 HotkeyPollThread 里做——直接用 GetAsyncKeyState 的 bit0 会被
    // 游戏/XXMI 的同键轮询抢掉锁存位（"有时有用有时没用"的根因）。
    if (TakeHotkeyFreeze()) {
      Log("[CTRL] freeze hotkey -> toggle freeze");
      if (MmdOwnsPose() || g_mmd.session.active || g_mmd.preview) { MmdStop(); UnfreezeCharacter(); RestoreBlendShapes(); return; }
      if (g_frozen) {
        UnfreezeCharacter();
        RestoreBlendShapes();
      } else {
        FreezeCharacter();
      }
    }
    // 冻结态维持：每帧强制关闭 Animator/动画组件/IK 组件（游戏会重新启用）
    MaintainFreeze();
    LONG mmdKeys = InterlockedExchange(&g_mmdHotkeyRequests, 0);
    if(mmdKeys)Log("[INPUT] MMD hotkey mask=%ld target=%s preview=%d",mmdKeys,
      g_mmdSquadBridge.hotkeyTarget&&g_mmdSquadBridge.hotkeyTarget()?"squad":"single",g_mmd.preview);
    if (mmdKeys & (1 << 2)) MmdPlaybackCommand(2);
    else if (mmdKeys & (1 << 3)) MmdPlaybackCommand(3);
    else if (mmdKeys & (1 << 1)) MmdPlaybackCommand(1);
    else if (mmdKeys & 1) MmdPlaybackCommand(0);
    poser_blender::Service();
    MmdTick();
    PublishFirstPersonContext();
  } __except (1) {
    Log("[POSER] GameFrameTick SEH exception caught");
  }
}

// 手动刷新：重跑角色骨骼/从骨/形态键重建链（某些场景无法切换角色时用）
static void RefreshCharacterBones() {
  MmdStop();
  ConsumeCapturedCharacter();
  TryCaptureFromPlayerController();
  RebuildCapturedCharacter();
  Log("[POSER] Manual bone refresh: human=%d", s_humanBoneCount);
}

// ---- 主面板：控制（冻结）+ 姿态编辑（Task 3.1）----
static void DrawPoserGuiBody() {
  ImGuizmo::BeginFrame(); // ImGuizmo 每帧初始化（draw list / 内部窗口），否则轮盘不绘制
  __try {
    if(!first_person::active.load())DrawSkeletonOverlay();
  } __except (1) {
    Log("[POSER] DrawSkeletonOverlay exception code=0x%X", GetExceptionCode());
  }
  __try {
    if(!first_person::active.load())HandleRigClick();
  } __except (1) {
    Log("[POSER] HandleRigClick exception code=0x%X", GetExceptionCode());
  }
  __try {
    if (!first_person::active.load() && !MmdOwnsPose()) IkSolveAll();
    if (!first_person::active.load() && !MmdOwnsPose()) DrawIkControllers();
  } __except (1) {
    Log("[POSER] IK controllers exception code=0x%X", GetExceptionCode());
  }
  poser_ui::NextPanel("Endfield Poser", {10, 10}, {}, {340, 100}, g_resetPanelLayoutFrames > 0);
  if (ImGui::Begin("Endfield Poser", nullptr,
                   ImGuiWindowFlags_NoCollapse |
                       ImGuiWindowFlags_AlwaysAutoResize |
                       (g_pinPanels ? ImGuiWindowFlags_NoMove : 0))) {
    ImGui::Text("v%s", POSER_VERSION);
    ImGui::SameLine();
    if (ImGui::SmallButton(u8"用户协议")) g_showUserAgreement = true;
    ImGui::SameLine();
    if(ImGui::SmallButton(u8"本次关闭 Poser")) {RequestToolClose();ImGui::End();return;}
    if(ImGui::IsItemHovered())ImGui::SetTooltip(u8"停止播放与联动，恢复角色和衣物，关闭工具。重启游戏后重新加载。");
    // 当前实际生效的热键（配置可能是老版本留下的值，别让用户以为"默认就是 L/P"）
    {
      char hk1[48] = {}, hk2[48] = {};
      HotkeyDisplay(g_guiToggleVK, g_guiToggleCtrl, hk1, sizeof(hk1));
      HotkeyDisplay(g_freezeVK, g_freezeCtrl, hk2, sizeof(hk2));
      ImGui::TextDisabled("\u547c\u51fa %s   \u51bb\u7ed3 %s", hk1, hk2);
      ImGui::SameLine();
      if (ImGui::SmallButton(u8"\u6253\u5f00\u65e5\u5fd7"))
        OpenLogInExplorer();
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip(u8"\u5f39\u51fa\u8d44\u6e90\u7ba1\u7406\u5668\u5e76\u9009\u4e2d"
                          u8" plugin\\poser_log.txt\uff08\u53d1\u7ed9\u4f5c\u8005\u5c31"
                          u8"\u62d6\u8fd9\u4e2a\u6587\u4ef6\uff09");
    }
    // 只在真的装了 XXMI/3DMigoto 时才提示撞键，避免没装的用户被无谓打扰
    if (g_hotkeyConflict && g_xxmiDetected)
      ImGui::TextDisabled("\u26a0 %s", g_hotkeyConflictMsg);
#if POSER_ENABLE_XXMI_BRIDGE
    DrawModBridgeConflictNotice();
#endif
    if (ImGui::CollapsingHeader(u8"快捷键设置")) {
      DrawHotkeySetting(u8"\u547c\u51fa / \u9690\u85cf\u9762\u677f",
                        "gui_toggle_key", &g_guiToggleVK, &g_guiToggleCtrl, 1);
      DrawHotkeySetting(u8"\u51bb\u7ed3 / \u89e3\u51bb", "freeze_key",
                        &g_freezeVK, &g_freezeCtrl, 2);
      const char *mmdLabels[] = {u8"MMD 播放", u8"MMD 暂停", u8"MMD 停止并恢复", u8"MMD 重置到首帧"};
      for (int i=0;i<4;++i)
        DrawHotkeySetting(mmdLabels[i],k_mmdHotkeyKeys[i],&g_mmdHotkeyVK[i],&g_mmdHotkeyCtrl[i],3+i);
      DrawHotkeySetting(u8"隐藏 / 恢复游戏 UI","clean_view_key",&g_cleanViewVK,&g_cleanViewCtrl,7);
      if (g_hotkeyRiskyMsg[0])
        ImGui::TextDisabled("\u26a0 %s", g_hotkeyRiskyMsg);
      ImGui::TextDisabled(u8"\u70b9\u201c\u6539\u952e\u201d\u540e\u6309\u4e0b"
                          u8"\u4f60\u60f3\u7528\u7684\u7ec4\u5408\uff08\u81ea\u52a8"
                          u8"\u5199\u56de poser_config.txt\uff09");
    }
    ImGui::Checkbox(u8"锁定窗口", &g_pinPanels);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(u8"\u9501\u5b9a\u9762\u677f\u4f4d\u7f6e\uff1a\u62d6\u706b\u67f4\u4eba\u65f6\u7a97\u53e3\u4e0d\u8ddf\u7740\u52a8\uff1b\u53d6\u6d88\u540e\u53ef\u62d6\u6807\u9898\u79fb\u52a8");
    ImGui::SameLine();
    if (ImGui::SmallButton(u8"重排窗口")) {
      g_pinPanels = false;
      g_resetPanelLayoutFrames = 2;
    }
    ImGui::TextDisabled(u8"按住 Alt 操作面板；拖动标题栏调整布局");
    poser_ui::DrawDisplaySettings();
    int frameLimit=poser_frame_limit::requested.load();
    int frameMode=frameLimit==30?1:frameLimit==60?2:0;
    if(ImGui::Combo(u8"游戏帧率",&frameMode,u8"不锁定（跟随游戏）\0锁定 30 FPS\0锁定 60 FPS\0"))
      poser_frame_limit::Request(frameMode==1?30:frameMode==2?60:0);
    if(ImGui::IsItemHovered())ImGui::SetTooltip(u8"限制整个游戏画面的目标帧率，单人、多人和 Blender 联动共用；不改变动作速度。关闭后恢复原来的帧率和垂直同步设置。仅本次运行生效。");
    if(frameMode||poser_frame_limit::held)ImGui::TextDisabled("%s",poser_frame_limit::status);
    {
      bool hide=poser_clean_view::requested.load()!=poser_clean_view::Visible;
      if(ImGui::Checkbox(u8"隐藏游戏 UI",&hide))
        poser_clean_view::Request(hide?poser_clean_view::GameOnly:poser_clean_view::Visible);
      char key[48]{};HotkeyDisplay(g_cleanViewVK,g_cleanViewCtrl,key,sizeof(key));
      ImGui::TextDisabled(u8"%s 隐藏 / 恢复游戏 UI；Esc 恢复",key);
      if(hide||poser_clean_view::Pending()||poser_clean_view::failed)ImGui::TextWrapped("%s",poser_clean_view::status);
    }
    DrawTransparentCapture();
    DrawMmdRecording();
    ImGui::Separator();
    ImGui::TextDisabled(g_charAnimator?u8"当前角色已就绪":u8"等待进入角色场景");
    ImGui::Checkbox(u8"\u663e\u793a\u9aa8\u9abc", &g_showBones);
    ImGui::SameLine();
    ImGui::Checkbox(u8"\u9aa8\u9abc\u53c2\u6570", &g_showBoneParams);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(u8"\u6253\u5f00\u9aa8\u9abc\u53c2\u6570\u7a97\u53e3\uff08\u65cb\u8f6c/\u4f4d\u7f6e\u6ed1\u6761\u3001\u6570\u503c\u8f93\u5165\u3001\u590d\u4f4d\u3001\u64a4\u9500\uff09");
    ImGui::SameLine();
    ImGui::TextDisabled("%s",
        g_selectedName[0] ? g_selectedName : u8"\u672a\u9009\u4e2d");
    ImGui::Checkbox(u8"\u5168\u91cf\u9aa8\u9abc(\u5fae\u8c03)", &g_fullBones);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(u8"\u9ed8\u8ba4\u53ea\u663e\u793a\u4e3b\u8981\u9aa8\u9abc\uff1b\u52fe\u9009\u540e\u53e0\u52a0\u5c42\u5c55\u793a/\u53ef\u62fe\u53d6\u6240\u6709\u9aa8\u9abc\uff08\u542b\u624b\u6307\u7b49\uff09\uff0c\u7528\u4e8e\u7cbe\u7ec6\u5fae\u8c03\u3002");
    if (g_fullBones && s_allBones.empty())
      RebuildAllBones();
    if (!g_fullBones && g_selectedTransform && FindTransformIndex(g_selectedTransform) < 0)
      SelectTransform(nullptr, nullptr);
    ImGui::Separator();
    ImGui::Checkbox(u8"MMD 播放器", &g_mmd.show);
    ImGui::Checkbox(u8"MMD 多人播放器", &g_squad.show);
    if (ImGui::Button(g_frozen ? u8"解冻角色" : u8"冻结角色")) {
      bool wasPlaying = MmdOwnsPose();
      if (wasPlaying) MmdStop();
      Log("[GUI] Freeze button clicked (frozen=%d animator=%p bones=%d)",
          (int)g_frozen, g_charAnimator, s_humanBoneCount);
      if (g_frozen || wasPlaying) {
        UnfreezeCharacter();
        RestoreBlendShapes();     // 形态键恢复冻结前原始值
      } else {
        FreezeCharacter();
      }
    }
    ImGui::SameLine();
    if (ImGui::Button(u8"\u5237\u65b0\u9aa8\u9abc")) // 刷新骨骼
      RefreshCharacterBones();
    ImGui::BeginDisabled(MmdOwnsPose());
    if (ImGui::Button(u8"\u5168\u90e8\u91cd\u7f6e")) // 所有骨回到冻结瞬间
      PoseOpResetToFreeze();
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(u8"\u6240\u6709\u9aa8\uff08\u542b\u4ece\u9aa8\uff09\u56de\u5230\u51bb\u7ed3\u77ac\u95f4\u59ff\u6001\uff0c\u76f8\u5f53\u4e8e\u64a4\u9500\u5168\u90e8\u624b\u52a8\u6446\u59ff");
    bool accPrev = g_freezeAccessories;
    ImGui::Checkbox(u8"\u51bb\u7ed3\u98d8\u5e26/\u88d9\u5b50/\u5934\u53d1",
                    &g_freezeAccessories);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip(u8"\u9ed8\u8ba4\u5173\uff1a\u51bb\u7ed3\u65f6\u98d8\u5e26/\u88d9\u5b50/\u5934\u53d1\u8ddf\u7740\u4e00\u8d77\u51bb\u4f4f\uff1b\u53d6\u6d88\u52fe\u9009\u5219\u4ece\u9aa8\u4fdd\u6301\u5b9e\u65f6\u6f14\u7b97");
    if (g_frozen && accPrev != g_freezeAccessories) {
      if (g_freezeAccessories) {
        if (s_accessoryChains.empty())
          RebuildAccessories();
        SetAllPhysicsEnabled(false);
      } else {
        SetAllPhysicsEnabled(true);
      }
    }
    ImGui::EndDisabled();
    // 根骨骼位置微调（整体位移；冻结态直接写回）
    DrawFirstPersonControls(false);
    void *rootT = nullptr;
    for (size_t i = 0; i < s_allBones.size(); i++)
      if (s_allBones[i].parentIdx < 0) {
        rootT = s_allBones[i].transform;
        break;
      }
    if (!rootT && s_humanBoneCount > 0)
      rootT = s_humanBones[0].transform; // 回退：Hips
    if (g_frozen && rootT && !MmdOwnsPose() && ImGui::CollapsingHeader(u8"人物位置微调")) {
      Vec3 lp = GetBoneLocalPos(rootT);
      // 必须用连续数组：SliderFloat3/InputFloat3 是按 &v[0] 连续写 3 个 float，
      // 之前用三个独立局部变量（&vx/&vy/&vz）不保证在栈上相邻 → 显示与写回错位。
      float rp[3] = {lp.x, lp.y, lp.z};
      bool changed = false;
      ImGui::TextDisabled(u8"\u4eba\u7269\u4f4d\u7f6e (Root XYZ)");
      ImGui::SetNextItemWidth(-1);
      changed |= ImGui::SliderFloat3(u8"##rootpos", rp, -10.0f, 10.0f, "%.2f");
      ImGui::SetNextItemWidth(-1);
      changed |= ImGui::InputFloat3(u8"##rootposin", rp, "%.4f");
      static float s_rootStep = 0.05f;
      ImGui::TextDisabled(u8"\u6b65\u957f");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(poser_ui::Scale(90));
      ImGui::InputFloat(u8"##rootstep", &s_rootStep, 0.0f, 0.0f, "%.3f");
      ImGui::TextDisabled("X");
      ImGui::SameLine();
      changed |= AxisStepper("rootx", &rp[0], s_rootStep);
      ImGui::SameLine();
      ImGui::TextDisabled("Y");
      ImGui::SameLine();
      changed |= AxisStepper("rooty", &rp[1], s_rootStep);
      ImGui::SameLine();
      ImGui::TextDisabled("Z");
      ImGui::SameLine();
      changed |= AxisStepper("rootz", &rp[2], s_rootStep);
      if (changed) {
        SetBoneLocalPos(rootT, Vec3{rp[0], rp[1], rp[2]});
      }
    }
    if(ImGui::CollapsingHeader(u8"诊断信息")) {
      ImGui::Text("Animator=%p  Bones=%d",g_charAnimator,s_humanBoneCount);
      ImGui::TextWrapped("Overlay: %s",g_overlayStatus);
    }
  }
  ImGui::End();

  // 旋转盘：全屏无交互窗口内绘制，避免被小窗口裁剪
  {
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    if (ImGui::Begin(u8"##rig_gizmo_layer", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoInputs)) {
      __try {
        if (!first_person::active.load() && !MmdOwnsPose()) DrawBoneRotationGizmo();
      } __except (1) {
        Log("[POSER] DrawBoneRotationGizmo exception code=0x%X",
            GetExceptionCode());
      }
      __try {
        if (!first_person::active.load() && !MmdOwnsPose()) DrawIkGizmo();
      } __except (1) {
        Log("[POSER] DrawIkGizmo exception code=0x%X", GetExceptionCode());
      }
    }
    ImGui::End();
    ImGui::PopStyleVar();
  }

  // 姿态预设库（独立窗口）
  poser_ui::NextPanel(u8"姿态库", {380, 500}, {}, {340, 120}, g_resetPanelLayoutFrames > 0);
  if (ImGui::Begin(u8"\u59ff\u6001\u5e93", nullptr,
                   ImGuiWindowFlags_NoCollapse |
                       ImGuiWindowFlags_AlwaysAutoResize |
                       (g_pinPanels ? ImGuiWindowFlags_NoMove : 0))) {
    DrawLibraryPanel();
  }
  ImGui::End();

  // 形态键面板（面部 BlendShape，Task 4.1）
  // 形态键面板内部用 BeginChild(size=(0,0)) 填满可用空间，和 AlwaysAutoResize 冲突
  // （子区域会塌成 0 → 内容看不见），所以这里保持固定初始尺寸、允许手动调整。
  poser_ui::NextPanel(u8"表情###\u5f62\u6001\u952e", {750, 10}, {360, 520}, {300, 240}, g_resetPanelLayoutFrames > 0);
  if (ImGui::Begin(u8"表情###\u5f62\u6001\u952e", nullptr,
                   ImGuiWindowFlags_NoCollapse |
                       (g_pinPanels ? ImGuiWindowFlags_NoMove : 0))) {
    DrawMorphPanel();
  }
  ImGui::End();

  // 骨骼层级面板（Blender 风格：树 + 搜索 + 选中骨参数）
  ImGui::BeginDisabled(MmdOwnsPose());
  DrawBoneTreePanel();
  ImGui::EndDisabled();
  DrawMmdPanel();
  DrawMmdSquadPanel();
  DrawMmdMotionIssuesPanel();
  DrawMmdMotionCalibrationPanel();
  if (g_resetPanelLayoutFrames > 0) --g_resetPanelLayoutFrames;
}

void GameFrameTick() { std::lock_guard<std::recursive_mutex> lock(g_poseMutex); GameFrameTickBody(); }
void DrawPoserGui() {
  if(!g_overlayPanelsDraw) {
    g_inputHoverGizmo=false;g_inputDragging=false;TakeLeftClick();
    return;
  }
  std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
  if(poser_close::Closing()) {
    ImGui::Begin("Endfield Poser",nullptr,ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextUnformatted(u8"正在关闭 Poser…");
    ImGui::TextWrapped(u8"正在恢复角色、镜头和衣物，请保持游戏运行。完成后面板自动关闭，重启游戏后重新加载。");
    ImGui::End();return;
  }
  SMCClearBindingPreview(); // A held preview button renews it during this draw.
  RuntimeThreadScope runtime;
  if (!runtime.ready) return;
  UpdateOverlayCursor();
  if (DrawUserAgreement()) {
    g_inputHoverGizmo = false;
    TakeLeftClick();
    return;
  }
  if(poser_recording::busy) {
    g_inputHoverGizmo=false;g_inputDragging=false;TakeLeftClick();
    DrawMmdRecordingProgress();return;
  }
  DrawPoserGuiBody();
}

// 外部控制（PostMessage WM_APP+90 触发，绕过反作弊输入拦截）：
// 1=冻结/解冻 2=T-pose
static void ExtControl(int code) {
  std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
  if(poser_close::Closing())return;
  RuntimeThreadScope runtime;
  if (!runtime.ready) return;
  if (!poser_agreement::Allowed()) return;
  if(MmdOwnsPose() || g_mmd.session.active || g_mmd.preview) { if(code==1){MmdStop();UnfreezeCharacter();} return; }
  switch (code) {
  case 1:
    if (g_frozen) {
      UnfreezeCharacter();
      RestoreBlendShapes();
    } else {
      FreezeCharacter();
    }
    break;
  case 2:
    ApplyTPose();
    break;
  default:
    break;
  }
}

// GUI 线程退出前收尾（在已 attach IL2CPP 的线程上执行）：
// 冻结状态下禁用插件/卸载时，把 Animator、IK、布料物理、形态键都还原回去，
// 否则头发布料会一直僵在冻结姿态。
static void OnGuiShutdownRestore() {
  poser_clean_view::Request(poser_clean_view::Visible);
  if(poser_close::Closing())return; // Already restored by the game-thread close flow.
  // During game shutdown its objects are being destroyed, not handed back to
  // gameplay. Avoid restoration, import joins or reattaching to a closing VM.
  if (RuntimeClosing()) {Log("[EXIT] editor stopped; skipped game-object restoration");return;}
  decltype(g_mmd.loader) mmdLoader;
  decltype(g_squad.loader) squadLoader;
  decltype(g_mmd.faceLoader) faceLoader;
  decltype(poser_blender::BeginShutdownTakeLoader()) blenderLoader;
  {
    std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
    mmd_camera::SetFixed(false);
    poser_capture::Cancel();
    first_person::Disable();
    s_mmdClosing.store(true);
    blenderLoader = poser_blender::BeginShutdownTakeLoader();
    if(HWND dialog=s_mmdDialog.load()) PostMessageW(dialog,WM_CLOSE,0,0);
    if(g_mmd.loading) { mmdLoader = std::move(g_mmd.loader); g_mmd.loading = false; }
    if(g_squad.loading) { squadLoader = std::move(g_squad.loader); g_squad.loading = false; }
    if(g_mmd.faceLibraryLoading) {
      faceLoader = std::move(g_mmd.faceLoader);
      g_mmd.faceLibraryLoading = false;
      if(g_mmd.faceLibrary.empty()) g_mmd.faceLibraryStarted = false;
    }
    poser_blender::restoreFixed = false;
    RuntimeThreadScope runtime;
    if (runtime.ready) {
      poser_blender::End();
      MmdStop();
      poser_blender::fixedReferences.reset();
    }
  }
  // Wait on background loaders without holding g_poseMutex or RuntimeThreadScope.
  if (blenderLoader.valid()) blenderLoader.wait();
  if (mmdLoader.valid()) mmdLoader.wait();
  if (squadLoader.valid()) squadLoader.wait();
  if (faceLoader.valid()) faceLoader.wait();
  if (RuntimeClosing() || poser_close::Closing()) return;
  {
    std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
    RuntimeThreadScope runtime;
    if (!runtime.ready) return;
    if (g_frozen) {
      Log("[POSER] shutdown: unfreeze + restore (frozen=%d)", (int)g_frozen);
      UnfreezeCharacter();
      RestoreBlendShapes();
    }
    ReleaseAllGrips(); // 后台还冻结着的角色也要把写者还回去
    SMCReleaseFreeze();
  }
  // Let the normal game callback finish cloth restoration without holding the
  // pose lock or issuing Unity cloth commands from the overlay thread.
  const ULONGLONG deadline=GetTickCount64()+1000;
  while (GetTickCount64()<deadline) {
    { std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
      if (!s_cloth.active && !s_cloth.releasing && !ClothSquadRestoring() &&
          !mmd_camera::restorePending.load() && !mmd_camera::fixedHolding.load() && !first_person::headHolding.load() && s_mmdVisibilityRetired.empty() && !mmd_visibility::CullingPending() && !poser_clean_view::Pending() && poser_blush::actors.empty() && !poser_capture::busy) return; }
    Sleep(10);
  }
  Log("[CLOTH-RESTORE-PENDING] game callback has not completed shutdown restoration");
}

static void RequestToolClose() {
  if(!poser_close::state.request())return;
  g_pluginEnabled=false;g_guiStartRequested.store(false,std::memory_order_release);
  g_webRunning=false;InterlockedExchange(&g_hotkeyPollRun,0);
  poser_clean_view::Request(poser_clean_view::Visible);
  poser_capture::Cancel();
  InterlockedExchange(&g_mmdHotkeyRequests,0);TakeHotkeyFreeze();
  s_mmdClosing=true;poser_blender::closing=true;
  if(HWND dialog=s_mmdDialog.load())PostMessageW(dialog,WM_CLOSE,0,0);
  if(HWND dialog=poser_blender::fileDialog.load())PostMessageW(dialog,WM_CLOSE,0,0);
  Log("[TOOL-CLOSE] requested; game-thread restoration pending; restart-only=1");
}
static bool ToolAttachmentsRestored() {
  if(poser_capture::busy)return false;
  if(poser_clean_view::Pending())return false;
  if(mmd_music_mute::Pending()||poser_frame_limit::held||!poser_blush::actors.empty())return false;
  if(mmd_camera::restorePending.load()||mmd_camera::fixedHolding.load()||first_person::headHolding.load()||
      !s_mmdVisibilityRetired.empty()||mmd_visibility::CullingPending()||!g_frozenGrips.empty())return false;
  for(unsigned slot=0;slot<ClothActorCount;++slot) {
    if(!s_ClothActorRequest.TryAt(slot)&&!s_clothActors.TryAt(slot))continue;
    ClothActorScope scope(slot);
    if(ClothActorEngaged(slot)||ClothBonePending()||ClothBoneLeased()||
        ClothAttachmentPending()||ClothCalfPending())return false;
  }
  return true;
}
static DWORD WINAPI ToolCloseWorker(LPVOID) {
  // No joins on Unity/overlay callbacks or under g_poseMutex. Keep trampoline
  // storage and this DLL resident for callbacks already inside the original;
  // disabling hooks restores their entry bytes without freeing live code.
  HMODULE retained=nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
      reinterpret_cast<LPCWSTR>(&ToolCloseWorker),&retained);
  HANDLE guiHandle = nullptr, hotkeyHandle = nullptr, webHandle = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_pluginLifecycleMutex);
    StopGuiThread();
    guiHandle = g_guiThreadHandle; g_guiThreadHandle = nullptr;
    hotkeyHandle = g_hotkeyThreadHandle; g_hotkeyThreadHandle = nullptr;
    webHandle = g_webThreadHandle; g_webThreadHandle = nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(poser_blender::queueMutex);
    poser_blender::closing = true;
    for (auto &cmd : poser_blender::queue) {
      cmd->cancelled = true;
      cmd->result.set_value(poser_blender::Error("Plugin is closing"));
    }
    poser_blender::queue.clear();
  }
  if (HWND dialog = poser_blender::fileDialog.load())
    PostMessageW(dialog, WM_CLOSE, 0, 0);
  for (HANDLE handle : {guiHandle, hotkeyHandle, webHandle}) {
    if (handle) { WaitForSingleObject(handle, INFINITE); CloseHandle(handle); }
  }
  decltype(poser_blender::BeginShutdownTakeLoader()) blenderLoader;
  decltype(g_mmd.loader) mmdLoader;
  decltype(g_squad.loader) squadLoader;
  decltype(g_mmd.faceLoader) faceLoader;
  {
    std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
    blenderLoader = poser_blender::BeginShutdownTakeLoader();
    if(g_mmd.loading){mmdLoader=std::move(g_mmd.loader);g_mmd.loading=false;}
    if(g_squad.loading){squadLoader=std::move(g_squad.loader);g_squad.loading=false;}
    if(g_mmd.faceLibraryLoading){faceLoader=std::move(g_mmd.faceLoader);g_mmd.faceLibraryLoading=false;}
  }
  if(blenderLoader.valid())blenderLoader.wait();
  if(mmdLoader.valid())mmdLoader.wait();
  if(squadLoader.valid())squadLoader.wait();
  if(faceLoader.valid())faceLoader.wait();
  if(!RuntimeClosing())BeginRuntimeQuit("user-tool-close");
  while(g_runtimeAdmission.active())Sleep(10);
  const auto result=MH_DisableHook(MH_ALL_HOOKS);
  if(result==MH_OK||result==MH_ERROR_NOT_INITIALIZED) {
    poser_close::state.phase=poser_close::Phase::Closed;
    Log("[TOOL-CLOSE] complete; actors-restored=1 services-stopped=1 hooks-disabled=1 restart-only=1");
  } else Log("[TOOL-CLOSE] hook detach failed=%d; services stopped, module retained",result);
  return 0;
}
static void ToolCloseMaintenance() {
  if(!poser_close::Closing()||!ClothOnMainThread()||RuntimeClosing())return;
  if(poser_close::state.beginRestore()) {
    poser_blender::End();mmd_camera::SetFixed(false);first_person::Disable();MmdStop();
    poser_blender::restoreFixed=false;poser_blender::fixedReferences.reset();
    if(g_frozen)UnfreezeCharacter();
    RestoreBlendShapes();ReleaseAllGrips();SMCReleaseFreeze();ResetSMCState();
    FreeGripHandle(s_editorSMC.retainedCore);s_editorSMC.retainedCore=0;
    g_charStates.clear();
    for(unsigned slot=0;slot<ClothActorCount;++slot) {
      if(!s_ClothActorRequest.TryAt(slot)&&!s_clothActors.TryAt(slot))continue;
      ClothActorScope scope(slot);ClothRequestPlayback(false);ClothRelease("user-tool-close");
    }
    Log("[TOOL-CLOSE] restoring; original cloth/camera callbacks retained until ready");
  }
  if(poser_close::state.phase!=poser_close::Phase::Restoring)return;
  MmdVisibilityDrain();
  if(poser_close::state.beginDrain(ToolAttachmentsRestored())) {
    HANDLE worker=CreateThread(nullptr,0,ToolCloseWorker,nullptr,0,nullptr);
    if(worker)CloseHandle(worker);
    else {poser_close::state.phase=poser_close::Phase::Restoring;Log("[TOOL-CLOSE] worker creation failed; retry on next game frame");}
  }
}

// 姿态文件扩展：从骨 + 形态键（skeleton.h 通过钩子调用，避免底层反向包含）
static void PoseCaptureExtras(PoseDoc &doc) {
  CollectAccessoryPoseEntries(doc.accBones);
  for (const BlendShapeSlot &s : s_blendShapes) {
    PoseMorph pm;
    pm.name = s.name;
    pm.value = s.value;
    doc.morphs.push_back(pm);
  }
}

static void PoseApplyExtras(const PoseDoc &doc) {
  int accApplied = ApplyAccessoryPoseEntries(doc.accBones);
  int morphApplied = 0;
  for (const PoseMorph &pm : doc.morphs) {
    for (BlendShapeSlot &s : s_blendShapes) {
      if (strcmp(s.name, pm.name.c_str()) != 0)
        continue;
      SetBlendShapeWeight(s, pm.value);
      morphApplied++;
      break;
    }
  }
  if (!doc.accBones.empty() || !doc.morphs.empty())
    Log("[POSER] Applied pose extras: %d/%d accessory bones, %d/%d morphs",
        accApplied, (int)doc.accBones.size(), morphApplied,
        (int)doc.morphs.size());
}

// 控制文件通道：外部（Codex）往 plugin\poser_control.txt 写命令，每帧执行后清空。
// 命令：toggle / freeze / tpose / reset
static void ProcessControlFileBody() {
  // File polling itself must not keep a managed runtime thread registered.
  if (RuntimeClosing() || poser_close::Closing()) return;
  static ULONGLONG s_nextControlPoll = 0;
  const ULONGLONG now = GetTickCount64();
  if (now < s_nextControlPoll) return;
  const std::wstring controlPath = PoserFilePath(L"poser_control.txt");
  if (controlPath.empty() || GetFileAttributesW(controlPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
    s_nextControlPoll = now + 50;
    return;
  }
  s_nextControlPoll = 0;

  std::lock_guard<std::recursive_mutex> lock(g_poseMutex);
  RuntimeThreadScope runtime;
  if (!runtime.ready) return;

  std::vector<std::string> commands;
  {
    FILE *f = _wfopen(controlPath.c_str(), L"r");
    if (!f)
      return;
    std::string buf(32768, '\0');
    while (fgets(buf.data(), int(buf.size()), f)) {
      if (!commands.empty() && !commands.back().empty() && commands.back().back() != '\n')
        commands.back() += buf.c_str();
      else
        commands.emplace_back(buf.c_str());
    }
    fclose(f);
    _wremove(controlPath.c_str());
  }
  try {
    for (std::string &cmd : commands) {
      if (poser_close::Closing()) break;
      if (cmd.size() >= 3 && memcmp(cmd.data(), "\xef\xbb\xbf", 3) == 0)
        cmd.erase(0, 3);
      while (!cmd.empty() &&
             (cmd.back() == '\n' || cmd.back() == '\r' || cmd.back() == ' '))
        cmd.pop_back();
      if (cmd.empty())
        continue;
      const char *line = cmd.c_str();
      if (strcmp(line, "close_poser") == 0) { RequestToolClose(); break; }
      if (!poser_agreement::Allowed() && strcmp(line, "toggle") != 0) {
        Log("[CTRL] command ignored: user agreement required");
        continue;
      }
      if (strncmp(line, "squad_load ", 11) == 0) {
        char *path = nullptr; int slot = int(strtol(line + 11, &path, 10));
        if (path && *path == ' ' && slot >= 1 && slot <= 4) MmdSquadLoad(slot - 1, false, std::filesystem::u8path(path + 1));
      } else if (strncmp(line, "squad_copy ", 11) == 0) {
        MmdSquadCopyToAll(atoi(line + 11) - 1);
      } else if (strncmp(line, "squad_seek ", 11) == 0) {
        double frame = strtod(line + 11, nullptr);
        if (std::isfinite(frame)) MmdSquadSeek(frame / 30.);
      } else if (strcmp(line, "squad_play") == 0) {
        g_squad.hotkeys = true; MmdSquadCommand(0);
      } else if (strcmp(line, "squad_pause") == 0) {
        MmdSquadCommand(1);
      } else if (strcmp(line, "squad_stop") == 0) {
        g_squad.hotkeys = true; MmdSquadCommand(2);
      } else if (strcmp(line, "squad_refresh") == 0) {
        g_squad.refresh = true; g_squad.show = true;
      } else if (strcmp(line, "squad_line") == 0) {
        for (int i = 0; i < 4; ++i) g_squad.slots[i].offset = {float(i) - 1.5f, 0, 0};
      } else if (strncmp(line, "mmd_load ", 9) == 0) {
        MmdBeginLoad(0, std::filesystem::u8path(line + 9));
      } else if (strncmp(line, "mmd_append ", 11) == 0) {
        MmdBeginLoad(1, std::filesystem::u8path(line + 11));
      } else if (strncmp(line, "mmd_pmx ", 8) == 0) {
        MmdBeginLoad(2, std::filesystem::u8path(line + 8));
      } else if (strncmp(line, "mmd_rig_load ", 13) == 0) {
        MmdBeginLoad(3, std::filesystem::u8path(line + 13));
      } else if (strncmp(line, "mmd_rig_save ", 13) == 0) {
        MmdBeginLoad(4, std::filesystem::u8path(line + 13));
      } else if (strncmp(line, "mmd_music ", 10) == 0) {
        MmdBeginLoad(5, std::filesystem::u8path(line + 10));
      } else if (strcmp(line, "mmd_play") == 0) {
        MmdPlaybackCommand(0);
      } else if (strcmp(line, "mmd_pause") == 0) {
        MmdPlaybackCommand(1);
      } else if (strcmp(line, "mmd_stop") == 0) {
        MmdPlaybackCommand(2);
      } else if (strcmp(line, "mmd_reset") == 0) {
        MmdPlaybackCommand(3);
      } else if (strcmp(line, "mmd_calibrate_preview") == 0) {
        MmdBeginCalibration();
      } else if (strcmp(line, "mmd_calibrate_confirm") == 0) {
        MmdConfirmCalibration();
      } else if (strcmp(line, "mmd_calibrate_auto") == 0) {
        if (!g_mmd.session.active && !g_mmd.loading && !MmdSquadBusy()) {
          g_mmd.profileRevision = -1;
          MmdPrepareProfile();
        }
      } else if (strncmp(line, "mmd_seek ", 9) == 0) {
        double frame = strtod(line + 9, nullptr);
        if (!std::isfinite(frame)) continue;
        if (MmdSquadBusy()) { MmdSquadSeek(frame / 30.); continue; }
        if (!g_mmd.session.active) MmdStart();
        if (MmdOwnsPose()) { MmdSeek(frame / 30.); MmdApplyFrame(); }
      } else if (strcmp(line, "toggle") == 0) {
        g_guiVisible = !g_guiVisible;
        Log("[CTRL] file toggle -> %d", (int)g_guiVisible);
      } else if (strcmp(line, "freeze") == 0) {
        if (MmdOwnsPose() || g_mmd.session.active || g_mmd.preview) { MmdStop(); UnfreezeCharacter(); RestoreBlendShapes(); continue; }
        if (g_frozen) {
          UnfreezeCharacter();
          RestoreBlendShapes();
        } else {
          FreezeCharacter();
        }
      } else if (strcmp(line, "tpose") == 0) {
        if (!MmdOwnsPose()) ApplyTPose();
      } else if (strcmp(line, "reset") == 0) {
        if (!MmdOwnsPose()) ApplyPoseSnapshot();
      } else if (strncmp(line, "select ", 7) == 0) {
        const char *boneName = line + 7;
        if (SelectBoneByName(boneName))
          Log("[CTRL] selected bone '%s' -> idx %d", boneName, g_selectedBone);
        else
          Log("[CTRL] bone not found: '%s'", boneName);
      } else if (strcmp(line, "bones") == 0) {
        Log("[CTRL] %d human bones:", s_humanBoneCount);
        for (int i = 0; i < s_humanBoneCount; i++)
          Log("[CTRL]   [%d] name='%s' human=%s", i, s_humanBones[i].name,
              HumanBoneName(s_humanBones[i].humanBone));
      } else {
        Log("[CTRL] unknown command: %s", line);
      }
    }
  } catch (const std::exception &e) {
    MmdStop();
    g_mmd.status = e.what();
    Log("[CTRL] command failed: %s", e.what());
  }
}

static void ProcessControlFile() {
  try { ProcessControlFileBody(); }
  catch (const std::exception &e) { Log("[CTRL] file poll failed: %s", e.what()); }
}

static void SignalGameQuit() {
  // No pose mutex, thread joins or Unity calls on the shutdown notification.
  g_guiStartRequested.store(false,std::memory_order_release);
  g_guiRunning=false;InterlockedExchange(&g_hotkeyPollRun,0);g_webRunning=false;
  g_frameRunning.store(false);
  // The fallback timer wakes at least every 9ms; avoid racing the GUI closing
  // its event handle by signalling it from another thread here.
  s_mmdClosing.store(true);
  if (HWND dialog=s_mmdDialog.load()) PostMessageW(dialog,WM_CLOSE,0,0);
}
static void FinalizeGameQuit() {
  std::unique_lock<std::recursive_mutex> lock(g_poseMutex,std::try_to_lock);
  if (!lock.owns_lock()) {Log("[EXIT] audio cleanup deferred; editor operation still finishing");return;}
  g_mmd.audio.close();
  Log("[EXIT] music stopped; runtime teardown may continue");
}

static DWORD WINAPI InitThread(LPVOID) {
  OpenLog(PoserFilePath(L"poser_log.txt").c_str());
  Log("[POSER] === Endfield Poser v%s attached (build %s %s) ===",
      POSER_VERSION, __DATE__, __TIME__);
  LogRuntimeModulePath("attached-host", nullptr);
  Log("[BUILD] %s", POSER_BUILD_FEATURES);
  LoadPoserConfig();
  poser_gaze::LoadProfiles();
  poser_blush::Load();
#if POSER_ENABLE_XXMI_BRIDGE
  ModBridgeStartup();
#endif
  ClothInitializeHost();
  poser_agreement::state.load(PoserFilePath(poser_agreement::kFileName));
  Log("[AGREEMENT] revision %d: %s", poser_agreement::kRevision,
      poser_agreement::Allowed() ? "already accepted" : "confirmation required");
  MmdSquadInstall();
  g_beforeCharacterChange = PrepareCharacterHandoff;
  g_renderPoseFinish=SecondaryBodyRender;
  s_clothTurnMotionClock=MmdSimulationNow;
  g_beforeGameRender=poser_recording::RenderPose;
  g_beforeFrameLock=poser_recording::FramePulse;
  g_afterGameRender=poser_recording::Rendered;
  g_onFreezeReleased=SMCReleaseFreeze;
  // 注册外部控制回调：PostMessage 通道（绕过反作弊对合成输入的拦截）
  SetExtControl(ExtControl);
  SetExtPollFn(ProcessControlFile);
  SetGuiShutdownFn(OnGuiShutdownRestore);
  g_poseCaptureExtras = PoseCaptureExtras;
  g_poseApplyExtras = PoseApplyExtras;
  HMODULE runtimeModule = WaitForRuntimeModule();
  if (!runtimeModule) return 0;
  Log("[POSER] Resolving IL2CPP...");
  if (!Resolve(runtimeModule)) {
    Log("[POSER] ERROR: GameAssembly.dll not found or exports missing");
    return 0;
  }
  auto hookStatus = MH_Initialize();
  if (hookStatus != MH_OK && hookStatus != MH_ERROR_ALREADY_INITIALIZED) {
    Log("[BOOT] MinHook initialization failed (%d)", hookStatus);
    return 0;
  }
  if (!WaitForRuntimeReady()) return 0;
  RuntimeThreadScope runtime;
  if (!runtime.ready) {
    Log("[POSER] ERROR: cannot attach initialization thread");
    return 0;
  }
  Log("[POSER] IL2CPP resolved. Initializing game hooks.");
  g_runtimeQuitSignal=SignalGameQuit;
  g_runtimeQuitFinalize=FinalizeGameQuit;
  InstallRuntimeShutdownHooks();
  if (RuntimeClosing()) return 0;
  InitGameHooks(); // Task 2.1：SetMainCharacter hook → 捕获 Animator/Entity
  g_characterFramePulse=[](){SampleGameRenderFrame(3);};
  mmd_camera::framePulse=[](){SampleGameRenderFrame(4);};
  mmd_camera::sampleClock=MmdSimulationNow;
  mmd_camera::needsCamera=[](){return poser_gaze::motionLock||poser_gaze::settings.mode==eye_gaze::Mode::Camera;};
  mmd_camera::afterCamera=[](void *camera) {
    mmd_visibility::AfterCamera(camera);
    SMCGazeCameraTick(camera);
    if(poser_recording::busy)poser_recording::AfterCamera(camera);
    if(poser_capture::busy)poser_capture::AfterCamera(camera,g_charAnimator,GetCharRootTransform(),FrameNow(),
      g_pluginEnabled&&poser_agreement::Allowed()&&!poser_close::Closing());
  };
  InstallSMCFaceHooks(); // Task 4.2：SkeletalMorph 表情 hook（参照 EIEM smc_face.h）
  s_clothThreadId = []() -> DWORD {
    DWORD observed=g_frameGameThreadId.load();
    return observed?observed:(g_gameHwnd?GetWindowThreadProcessId(g_gameHwnd,nullptr):0);
  };
  s_clothHostEnabled=[](){return g_pluginEnabled.load();};
  s_clothHostIdle=[](){return !MmdOwnsPose()&&!MmdSquadBusy()&&!g_mmd.preview;};
  g_gameMaintenance = []() {
    if(g_guiStartRequested.load(std::memory_order_acquire)&&
       g_pluginInitialized.load(std::memory_order_acquire)&&
       g_pluginEnabled.load(std::memory_order_acquire)&&
       !g_guiRunning.load(std::memory_order_acquire)&&
       !RuntimeClosing()&&!poser_close::Closing()) {
      std::unique_lock<std::mutex> lifeLock(g_pluginLifecycleMutex,std::try_to_lock);
      if(lifeLock.owns_lock())TryStartEnabledGuiLocked();
    }
    const bool allowed=g_pluginEnabled&&poser_agreement::Allowed()&&!poser_close::Closing();
    mmd_music_mute::Tick(FrameNow(),allowed&&!g_mmdOfflineRecording&&g_mmd.muteGameMusic&&
        g_mmd.musicEnabled&&g_mmd.musicVolume>0&&g_mmd.audio.running());
    poser_clean_view::Tick(FrameNow(),allowed);poser_recording::Tick(FrameNow(),allowed);
    poser_capture::Maintenance(FrameNow(),allowed);poser_frame_limit::Tick(FrameNow(),allowed);
    ClothServiceActors();poser_blush::enabled=g_pluginEnabled&&!poser_close::Closing();
    if(!poser_blush::enabled)poser_blush::RestoreAll();MmdVisibilityDrain();ToolCloseMaintenance();
  };
  InstallFrameHook();
  mmd_camera::Initialize();
  StartWebServer(); // 独立 UI：localhost HTTP 服务器（浏览器打开控制窗口）
  Log("[POSER] Starting GUI thread.");
  {
    std::lock_guard<std::mutex> lock(g_pluginLifecycleMutex);
    g_pluginInitialized.store(true, std::memory_order_release);
    if (g_pluginEnabled.load(std::memory_order_acquire)) {
      g_guiStartRequested.store(true, std::memory_order_release);
      TryStartEnabledGuiLocked();
    }
  }
  return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    HANDLE thread = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    if (thread) CloseHandle(thread);
  }
  return TRUE;
}

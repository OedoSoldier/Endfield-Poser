#pragma once
#include "editor/panel_scale.h"

// Task 3.3：姿态预设库面板。
// 展示 plugin/poses/*.poser.json，点选加载/覆盖/删除；输入名字可另存为。
// 复用 math/pose_file.h 的 PoseDoc 序列化 + game/skeleton.h 的采集/应用。

#include "imgui.h"
#include "core/game_hooks.h"
#include "config.h"
#include "game/skeleton.h"
#include "math/pose_file.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

static std::vector<std::string> g_poseFiles;
static int g_selectedPose = -1;
static char g_poseName[128] = "";
static char g_poseStatus[256] = "";

static std::wstring EnsurePoseDirectoryW() {
  std::wstring dir = DefaultPoseDirectoryW();
  if (!dir.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(dir), ec);
  }
  return dir;
}

static std::vector<std::string> ListPoseFileNamesUtf8() {
  std::vector<std::string> out;
  const std::wstring dir = EnsurePoseDirectoryW();
  if (dir.empty())
    return out;
  const std::wstring pat = dir + L"\\*.poser.json";
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW(pat.c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE)
    return out;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
      std::string utf8 = PoserWideToUtf8(fd.cFileName);
      if (!utf8.empty())
        out.push_back(std::move(utf8));
    }
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return out;
}

static void RefreshPoseList() {
  g_selectedPose = -1;
  g_poseFiles = ListPoseFileNamesUtf8();
}

static std::wstring PoseFilePathW(int idx) {
  const std::wstring dir = DefaultPoseDirectoryW();
  const std::wstring fn =
      PoserUtf8ToWide(g_poseFiles[idx].data(), g_poseFiles[idx].size(), false);
  return (dir.empty() || fn.empty()) ? std::wstring{} : (dir + L"\\" + fn);
}

// 自动编号：Pose_001, Pose_002, ...（跳过已存在的最大号）
static void MakeNextPoseName(char *out, size_t sz) {
  int maxN = 0;
  for (const auto &f : g_poseFiles) {
    int n = 0;
    if (sscanf(f.c_str(), "Pose_%d.poser.json", &n) == 1 && n > maxN)
      maxN = n;
  }
  snprintf(out, sz, "Pose_%03d", maxN + 1);
}

static bool IsValidPoseFileStem(std::string_view name) {
  if (name.empty() || name.size() > 192 || name == "." || name == "..")
    return false;
  if (name.back() == ' ' || name.back() == '.')
    return false;
  for (unsigned char ch : name) {
    if (ch < 32 || strchr("\\/:*?\"<>|", static_cast<char>(ch)))
      return false;
  }
  const std::wstring wide = PoserUtf8ToWide(name.data(), name.size(), true);
  if (wide.empty() || wide.size() > 64 || wide.back() == L' ' || wide.back() == L'.')
    return false;
  size_t dot = name.find('.');
  std::string_view base = (dot == std::string_view::npos) ? name : name.substr(0, dot);
  while (!base.empty() && base.back() == ' ')
    base.remove_suffix(1);
  if (base.size() == 3 || base.size() == 4) {
    char up[5] = {};
    for (size_t i = 0; i < base.size(); ++i)
      up[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(base[i])));
    if (base.size() == 3 &&
        (strcmp(up, "CON") == 0 || strcmp(up, "PRN") == 0 ||
         strcmp(up, "AUX") == 0 || strcmp(up, "NUL") == 0))
      return false;
    if (base.size() == 4 && up[3] >= '0' && up[3] <= '9' &&
        (strncmp(up, "COM", 3) == 0 || strncmp(up, "LPT", 3) == 0))
      return false;
  }
  return true;
}

static std::wstring PoseStemWidePath(std::string_view stem, bool ensureDir = false) {
  const std::wstring dir = ensureDir ? EnsurePoseDirectoryW() : DefaultPoseDirectoryW();
  const std::wstring wstem = PoserUtf8ToWide(stem.data(), stem.size(), true);
  return (dir.empty() || wstem.empty()) ? std::wstring{} : (dir + L"\\" + wstem + L".poser.json");
}

static void SavePoseToFile(const char *name) {
  if (s_humanBoneCount <= 0) {
    snprintf(g_poseStatus, sizeof(g_poseStatus),
             "\u5148\u51bb\u7ed3\u5e76\u6446\u597d\u59ff\u52bf"); // 先冻结并摆好姿势
    return;
  }
  char autoName[64];
  if (!name || !name[0]) {
    RefreshPoseList(); // 确保编号基于最新文件列表
    MakeNextPoseName(autoName, sizeof(autoName));
    name = autoName;
  } else if (!IsValidPoseFileStem(name)) {
    snprintf(g_poseStatus, sizeof(g_poseStatus),
             u8"名称无效（不能包含 \\ / : * ? \" < > | 或系统保留名，且不超过 64 字符）");
    return;
  }
  const std::wstring wpath = PoseStemWidePath(name, true);
  PoseDoc doc = CapturePoseDoc(name);
  std::string json = PoseToJson(doc);
  std::string fileName = std::string(name) + ".poser.json";
  std::string displayPath = PoserWideToUtf8(wpath);
  FILE *f = wpath.empty() ? nullptr : _wfopen(wpath.c_str(), L"wb");
  if (f) {
    bool ok = fwrite(json.data(), 1, json.size(), f) == json.size();
    if (fclose(f) != 0) ok = false;
    snprintf(g_poseStatus, sizeof(g_poseStatus),
             ok ? "\u5df2\u4fdd\u5b58 %s" : "\u4fdd\u5b58\u5931\u8d25 %s",
             ok ? name : displayPath.c_str());
  } else {
    snprintf(g_poseStatus, sizeof(g_poseStatus),
             "\u4fdd\u5b58\u5931\u8d25 %s", displayPath.c_str());
  }
  RefreshPoseList();
  for (size_t i = 0; i < g_poseFiles.size(); i++) {
    if (g_poseFiles[i] == fileName) {
      g_selectedPose = (int)i;
      break;
    }
  }
}

static void LoadPoseFromFile(int idx) {
  if(MmdOwnsPose()) { snprintf(g_poseStatus,sizeof(g_poseStatus),"Stop MMD playback before loading a pose"); return; }
  if (idx < 0 || idx >= (int)g_poseFiles.size())
    return;
  const std::wstring wpath = PoseFilePathW(idx);
  FILE *f = wpath.empty() ? nullptr : _wfopen(wpath.c_str(), L"rb");
  if (!f)
    return;
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  if (sz <= 0 || sz > 16 * 1024 * 1024) {
    fclose(f);
    snprintf(g_poseStatus, sizeof(g_poseStatus), "\u89e3\u6790\u5931\u8d25 %s",
             g_poseFiles[idx].c_str());
    return;
  }
  fseek(f, 0, SEEK_SET);
  std::string text(static_cast<size_t>(sz), '\0');
  size_t got = fread(&text[0], 1, static_cast<size_t>(sz), f);
  fclose(f);
  text.resize(got);
  try {
    PoseDoc doc = PoseFromJson(text);
    ApplyPoseDoc(doc);
    snprintf(g_poseStatus, sizeof(g_poseStatus), "\u5df2\u52a0\u8f7d %s",
             g_poseFiles[idx].c_str());
  } catch (...) {
    snprintf(g_poseStatus, sizeof(g_poseStatus), "\u89e3\u6790\u5931\u8d25 %s",
             g_poseFiles[idx].c_str());
  }
}

static void DeletePoseFile(int idx) {
  if (idx < 0 || idx >= (int)g_poseFiles.size())
    return;
  const std::wstring wpath = PoseFilePathW(idx);
  if (!wpath.empty() && DeleteFileW(wpath.c_str()))
    snprintf(g_poseStatus, sizeof(g_poseStatus), "\u5df2\u5220\u9664 %s",
             g_poseFiles[idx].c_str());
  else
    snprintf(g_poseStatus, sizeof(g_poseStatus), u8"删除失败 %s",
             g_poseFiles[idx].c_str());
  RefreshPoseList();
}

static void DrawLibraryPanel() {
  ImGui::TextDisabled(u8"\u59ff\u6001\u9884\u8bbe (plugin/poses/*.poser.json)");
  ImGui::Separator();

  if (ImGui::SmallButton(u8"\u4fdd\u5b58\u9884\u8bbe")) // 一键保存（自动编号）
    SavePoseToFile(g_poseName[0] ? g_poseName : nullptr);
  ImGui::SameLine();
  if (ImGui::SmallButton(u8"\u5237\u65b0\u5217\u8868"))
    RefreshPoseList();
  ImGui::Separator();

  if (g_poseFiles.empty()) {
    ImGui::TextDisabled(u8"\uff08\u6682\u65e0\u9884\u8bbe\uff09");
  } else {
    ImGui::BeginChild("##poselist", poser_ui::Size(0, 160), true);
    for (size_t i = 0; i < g_poseFiles.size(); i++) {
      bool sel = ((int)i == g_selectedPose);
      if (ImGui::Selectable(g_poseFiles[i].c_str(), sel))
        g_selectedPose = (int)i;
    }
    ImGui::EndChild();

    ImGui::Spacing();
    const bool hasSelection =
        g_selectedPose >= 0 && g_selectedPose < (int)g_poseFiles.size();
    ImGui::BeginDisabled(MmdOwnsPose());
    if (ImGui::SmallButton(u8"\u52a0\u8f7d") && hasSelection)
      LoadPoseFromFile(g_selectedPose);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton(u8"\u8986\u76d6\u4fdd\u5b58") && hasSelection) {
      std::string fn = g_poseFiles[g_selectedPose];
      const char *ext = ".poser.json";
      size_t p = fn.rfind(ext);
      if (p != std::string::npos)
        fn = fn.substr(0, p);
      SavePoseToFile(fn.c_str());
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(u8"\u5220\u9664") && hasSelection)
      DeletePoseFile(g_selectedPose);
  }

  if (g_poseStatus[0]) {
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.6f, 0.9f, 0.6f, 1.0f), "%s", g_poseStatus);
  }

  // ---- 命名 + 保存位置提示 ----
  ImGui::Separator();
  ImGui::TextDisabled(u8"命名");
  ImGui::SetNextItemWidth(-1);
  ImGui::InputTextWithHint("##posename", u8"名称（留空则自动编号 Pose_001）",
                           g_poseName, sizeof(g_poseName));
  ImGui::Checkbox(u8"不保存/不套用表情", &g_poseSkipFaceBones);
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(
        u8"默认勾选：姿态只含身体与从骨。眼/下巴由 SMC 表情驱动，跨角色套用会错乱\n"
        u8"取消勾选：姿态会带上眼睛/下巴（仅同角色使用）");
  ImGui::TextDisabled(u8"保存位置：%s", g_defaultPoseDir);
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip(u8"改路径：poser_config.txt 里的 default_pose_dir");
}

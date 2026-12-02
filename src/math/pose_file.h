#pragma once
#include "math/quat_math.h"
#include <cmath>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <vector>

struct PoseBone { std::string name; Vec3 pos; Quat rot; };
struct PoseMorph { std::string name; float value; };

struct PoseDoc {
    std::string name;
    bool restRel = false;  // false=绝对 local 变换（新格式，默认）；true=相对 A-pose 的增量（旧格式，仅兼容）
    std::vector<PoseBone> bones;
    std::vector<PoseBone> accBones; // 从骨（头发/裙子/飘带等）的绝对 local 变换
    std::vector<PoseMorph> morphs;
};

inline std::string PoseToJson(const PoseDoc& d){
    nlohmann::json j;
    j["name"] = d.name;
    j["restRel"] = d.restRel;
    for (auto& b : d.bones)
        j["bones"].push_back({{"n",b.name},{"p",{b.pos.x,b.pos.y,b.pos.z}},
                              {"r",{b.rot.x,b.rot.y,b.rot.z,b.rot.w}}});
    for (auto& b : d.accBones)
        j["acc"].push_back({{"n",b.name},{"p",{b.pos.x,b.pos.y,b.pos.z}},
                            {"r",{b.rot.x,b.rot.y,b.rot.z,b.rot.w}}});
    for (auto& m : d.morphs)
        j["morphs"].push_back({{"n",m.name},{"v",m.value}});
    return j.dump(2);
}

inline PoseBone ParsePoseBoneEntry(const nlohmann::json& e){
    if (!e.is_object() || !e.contains("n") || !e["n"].is_string() ||
        !e.contains("p") || !e["p"].is_array() || e["p"].size() < 3 ||
        !e.contains("r") || !e["r"].is_array() || e["r"].size() < 4)
        throw std::runtime_error("Invalid pose bone entry");
    const auto& p = e["p"];
    const auto& r = e["r"];
    if (!p[0].is_number() || !p[1].is_number() || !p[2].is_number() ||
        !r[0].is_number() || !r[1].is_number() || !r[2].is_number() || !r[3].is_number())
        throw std::runtime_error("Invalid pose bone number");
    PoseBone b;
    b.name = e["n"].get<std::string>();
    b.pos = {p[0].get<float>(), p[1].get<float>(), p[2].get<float>()};
    b.rot = {r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>()};
    if (!std::isfinite(b.pos.x) || !std::isfinite(b.pos.y) || !std::isfinite(b.pos.z) ||
        !std::isfinite(b.rot.x) || !std::isfinite(b.rot.y) ||
        !std::isfinite(b.rot.z) || !std::isfinite(b.rot.w))
        throw std::runtime_error("Non-finite pose bone transform");
    const float qLen = QuatLen(b.rot);
    if (!std::isfinite(qLen) || qLen <= 1e-6f)
        throw std::runtime_error("Zero or overflow pose bone quaternion");
    b.rot = {b.rot.x / qLen, b.rot.y / qLen, b.rot.z / qLen, b.rot.w / qLen};
    return b;
}

inline PoseDoc PoseFromJson(const std::string& s){
    PoseDoc d;
    auto j = nlohmann::json::parse(s);
    if (!j.is_object())
        throw std::runtime_error("Invalid pose document");
    if (j.contains("name")) {
        if (!j["name"].is_string()) throw std::runtime_error("Invalid pose name");
        d.name = j["name"].get<std::string>();
    }
    if (j.contains("restRel")) {
        if (!j["restRel"].is_boolean()) throw std::runtime_error("Invalid pose restRel");
        d.restRel = j["restRel"].get<bool>();
    }
    if (j.contains("bones") && !j["bones"].is_null()) {
        if (!j["bones"].is_array()) throw std::runtime_error("Invalid pose bones");
        for (const auto& e : j["bones"])
            d.bones.push_back(ParsePoseBoneEntry(e));
    }
    if (j.contains("morphs") && !j["morphs"].is_null()) {
        if (!j["morphs"].is_array()) throw std::runtime_error("Invalid pose morphs");
        for (const auto& e : j["morphs"]) {
            if (!e.is_object() || !e.contains("n") || !e["n"].is_string() ||
                !e.contains("v") || !e["v"].is_number())
                throw std::runtime_error("Invalid pose morph entry");
            const float v = e["v"].get<float>();
            if (!std::isfinite(v))
                throw std::runtime_error("Non-finite pose morph weight");
            d.morphs.push_back({e["n"].get<std::string>(), v});
        }
    }
    if (j.contains("acc") && !j["acc"].is_null()) {
        if (!j["acc"].is_array()) throw std::runtime_error("Invalid pose acc");
        for (const auto& e : j["acc"])
            d.accBones.push_back(ParsePoseBoneEntry(e));
    }
    return d;
}

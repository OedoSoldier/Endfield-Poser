#pragma once
#include <cstddef>
#include <cstring>

namespace eiem_cloth_asset {
// A recipe signature belongs to one prefab revision. Never accept the
// cross product of independently approved prefabs and signatures.
struct ClothSourceRevision { const char *prefab,*signature; };
template<std::size_t N>
inline const char *SourceSignature(const ClothSourceRevision (&versions)[N],const char *sha) {
  if(sha)for(const auto &v:versions)if(!strcmp(sha,v.prefab))return v.signature;
  return nullptr;
}
template<std::size_t N>
inline bool SourceRevisionMatches(const ClothSourceRevision (&versions)[N],const char *sha,const char *signature) {
  const auto expected=SourceSignature(versions,sha);
  return expected&&signature&&!strcmp(signature,expected);
}
}

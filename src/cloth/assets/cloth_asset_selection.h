#pragma once
#include "cloth_asset_model.h"
#include "cloth_asset_prebuild.h"
#include "cloth_asset_dense.h"

namespace eiem_cloth_asset {
struct SourceBranch {
  std::vector<int64_t> ids,ignored,excluded,prebuildOmitted;
  std::map<int64_t,int> columns;
};
inline SourceBranch EffectiveBranch(Scene &s,const Value &sd) {
  std::vector<int64_t> roots;
  for(const auto &v:sd.At("rootBones").List()){const auto id=v.LocalRef();Need(id!=0,"auto-null-original-root");roots.push_back(id);}
  SourceBranch out;const auto full=s.Branch(roots,&out.columns);Need(full.size()<=512,"auto-source-branch-budget");
  std::set<int64_t> removed,declared;
  if(sd.Has("ignoreFromRootBones"))for(const auto &v:sd.At("ignoreFromRootBones").List()) {
    const auto id=v.LocalRef();Need(id&&out.columns.count(id)&&declared.insert(id).second&&
        std::find(roots.begin(),roots.end(),id)==roots.end(),"auto-ignore-reference-outside-or-duplicate-root");
    out.ignored.push_back(id);
    for(auto b:s.Branch({id}))removed.insert(b);
  }
  Need(out.ignored.size()<=128&&removed.size()<=256,"auto-ignore-branch-budget");
  for(auto b:full)if(removed.count(b)){out.excluded.push_back(b);out.columns.erase(b);}else out.ids.push_back(b);
  Need(out.ids.size()<=128,"auto-bone-budget");return out;
}
inline void PrebuildSourceClosure(Scene &s,int64_t component,const Value &data2,SourceBranch &branch) {
  if(!data2.Has("preBuildData")||!data2.At("preBuildData").At("enabled").Int())return;
  Need(component!=0,"auto-prebuild-component-missing");
  const auto cached=SourcePrebuildAttributes(data2);
  std::set<int64_t> omitted;for(auto b:branch.ids)if(!cached.count(b)){
    const auto parent=s.Parent(b);Need(cached.count(parent)&&s.children[b].empty(),"auto-prebuild-omitted-nonleaf-or-uncached-parent");
    const auto go=s.file.Get(b).At("m_GameObject").LocalRef();
    for(const auto &o:s.file.objects){const int type=s.file.Class(o.first);if(type==1||o.first==b)continue;const auto &v=s.file.Get(o.first);
      if(v.Has("m_GameObject"))Need(v.At("m_GameObject").LocalRef()!=go,"auto-prebuild-omitted-leaf-has-component");
      if(type==137)for(const auto &r:v.At("m_Bones").List())Need(r.LocalRef()!=b,"auto-prebuild-omitted-leaf-render-bound");
      if(type==114){const auto &sd=v.At("serializeData");if(sd.Has("rootBones"))for(const auto &r:sd.At("rootBones").List())Need(r.LocalRef()!=b,"auto-prebuild-omitted-leaf-other-owner");}}
    Need(omitted.insert(b).second&&omitted.size()<=16,"auto-prebuild-omitted-leaf-budget");
  }
  if(omitted.empty())return;
  std::vector<int64_t> kept;for(auto b:branch.ids)if(omitted.count(b)){branch.prebuildOmitted.push_back(b);branch.columns.erase(b);}else kept.push_back(b);
  Need(kept.size()==cached.size(),"auto-prebuild-closure-outside-source");branch.ids=std::move(kept);
}
inline std::vector<int> MatchSelection(const std::vector<Point> &samples,const std::vector<int> &flags,const std::vector<Point> &bones) {
  Need(!samples.empty()&&samples.size()==flags.size()&&samples.size()<=512&&!bones.empty(),"auto-selection-size");
  std::vector<bool> covered(samples.size());std::vector<int> result;
  for(int f:flags)Need(f>=0&&f<=2,"auto-selection-flag");
  for(auto b:bones) {
    int attribute=-1;
    for(size_t n=0;n<samples.size();++n)if(Distance(samples[n],b)<=.001) {
      Need(attribute<0||attribute==flags[n],"auto-selection-conflicting-coincident-attributes");
      attribute=flags[n];covered[n]=true;
    }
    Need(attribute>=0,"auto-selection-unmapped-bone");result.push_back(attribute);
  }
  Need(std::all_of(covered.begin(),covered.end(),[](bool b){return b;}),"auto-selection-unmapped-source-sample");return result;
}
inline std::vector<int> SpatialSelection(const std::vector<Point> &samples,const std::vector<int> &flags,
    const std::vector<Point> &bones,double radius,bool exactDominance=false) {
  Need(!samples.empty()&&samples.size()==flags.size()&&samples.size()<=512&&!bones.empty()&&bones.size()<=128&&
      std::isfinite(radius)&&radius>0,"auto-selection-spatial-input");
  for(auto p:samples)for(double x:p)Need(std::isfinite(x),"auto-selection-spatial-nonfinite");
  for(auto p:bones)for(double x:p)Need(std::isfinite(x),"auto-selection-spatial-nonfinite");
  for(int f:flags)Need(f>=0&&f<=2,"auto-selection-flag");
  std::vector<int> result;std::vector<bool> used(samples.size());std::vector<double> distances(samples.size());bool allExact=true;
  for(auto p:bones) {
    double nearest=std::numeric_limits<double>::infinity();size_t first=0;
    for(size_t n=0;n<samples.size();++n){distances[n]=Distance(samples[n],p);if(distances[n]<nearest){nearest=distances[n];first=n;}}
    Need(nearest<=radius,"auto-selection-spatial-outside-radius");allExact&=nearest<=1e-5;
    for(size_t n=0;n<samples.size();++n) {
      if(distances[n]<=nearest+1e-5){Need(flags[n]==flags[first],"auto-selection-spatial-conflicting-attributes");used[n]=true;}
      if(Distance(samples[n],samples[first])>1e-5)
        Need(nearest<=distances[n]*.05,"auto-selection-spatial-ambiguous-neighbour");
    }
    result.push_back(flags[first]);
  }
  for(size_t n=0;n<samples.size();++n)Need(used[n]||flags[n]==1||(exactDominance&&allExact),"auto-selection-spatial-unmapped-nonfixed-sample");
  return result;
}
inline std::map<int64_t,int> SourceSelection(Scene &s,int64_t component,const Value &data2,const std::vector<int64_t> &ids,bool *spatial=nullptr,bool exactDominance=false) {
  if(spatial)*spatial=false;
  const auto &selection=data2.At("selectionData"),&raw=selection.At("attributes");
  std::vector<Point> samples,world,local;std::vector<int> flags;
  for(const auto &p:selection.At("positions").List())samples.push_back(Vec(p));
  if(raw.kind==Value::Blob)for(auto f:raw.bytes)flags.push_back(f);
  else for(const auto &f:raw.List())flags.push_back(int(f.kind==Value::Integer?f.Int():f.At("Value").Int()));
  const auto inverse=Inverse(s.World(s.TransformId(component)));
  for(auto id:ids){world.push_back(Transform(s.World(id),{0,0,0}));local.push_back(Transform(inverse,world.back()));}
  const bool mimino=SourceMiminoCoat(s.file.sha.c_str(),s.Name(component).c_str());
  if(mimino||(s.file.sha==SweetpiePrefab&&
      (s.Name(component)=="MC_sweetpie_jacket_L"||s.Name(component)=="MC_sweetpie_jacket_R"))) {
    // The jacket's unskinned collider leaves moved after selection authoring.
    // Native nearest-sample selection still gives them Move; the cloth points
    // themselves retain exact samples. Keep helpers out of the simulated sheet.
    const bool left=s.Name(component)=="MC_sweetpie_jacket_L";
    Need(ids.size()==size_t(mimino?36:left?20:16)&&samples.size()==size_t(mimino?37:left?18:16)&&
        flags.size()==samples.size(),"short-jacket-selection-count");
    const double radius=selection.At("maxConnectionDistance").Number();std::map<int64_t,int> out;
    for(size_t n=0;n<ids.size();++n){double distance=1e100;int attribute=-1;
      for(size_t k=0;k<samples.size();++k){const double d=Distance(samples[k],local[n]);
        if(d<distance-1e-6){distance=d;attribute=flags[k];}
        else if(std::abs(d-distance)<=1e-6)Need(attribute==flags[k],"short-jacket-selection-ambiguous");}
      const auto &name=s.Name(ids[n]);const bool helper=name.size()>9&&name.compare(name.size()-9,9,"_collider")==0;
      int expected=s.Name(s.Parent(ids[n]))=="Bip001_Spine2"?1:2;
      double limit=helper?.04:.001;
      if(mimino) {
        // Four tips share Move samples up to 43.27 mm away. The skinned
        // pockets stay unselected and columns b/c retain a second anchor.
        limit=helper&&name.find("_04_jnt_collider")!=std::string::npos?.044:.00001;
        if(name.find("_coatPocket_")!=std::string::npos)expected=0;
        else if(!helper&&(name.find("_jacket_b_02_")!=std::string::npos||
                          name.find("_jacket_c_02_")!=std::string::npos))expected=1;
      }
      Need(distance<radius&&distance<limit,"short-jacket-selection-offset");
      Need(attribute==expected,"short-jacket-selection-attribute");out[ids[n]]=attribute;
    }return out;
  }
  if(JsspsiPrefab(s.file.sha.c_str())&&
      (s.Name(component)=="MC_jsspsi_sleeve_L"||s.Name(component)=="MC_jsspsi_sleeve_R")) {
    Need(ids.size()==7&&samples.size()==7&&flags.size()==7,"si-sleeve-selection-count");std::map<int64_t,int> out;
    for(size_t n=0;n<ids.size();++n){Need(flags[n]==(n?2:1)&&Distance(samples[n],local[n])<.045,"si-sleeve-selection-reference");
      for(size_t k=0;k<samples.size();++k)if(k!=n)Need(Distance(samples[n],local[n])<Distance(samples[k],local[n])*.5,"si-sleeve-selection-order");out[ids[n]]=flags[n];}
    return out;
  }
  // These offset collider children were added after the selection was authored.
  // Native ApplySelectionAttribute still assigns the nearest sample inside its
  // search radius. Preserve that source attribute; exclude their candidate
  // simulation separately in PassiveSourceLeaves.
  if(JsspsiPrefab(s.file.sha.c_str())&&s.Name(component)=="MC_jsspsi_Skirt") {
    std::vector<Point> cloth;std::vector<int64_t> chain;std::set<std::string> names;
    for(size_t n=0;n<ids.size();++n){const auto name=s.Name(ids[n]);
      if(name.size()>9&&name.compare(name.size()-9,9,"_Collider")==0){Need(s.children[ids[n]].empty()&&
          s.Name(s.Parent(ids[n])).find("_skirtA_")!=std::string::npos,"si-skirt-collider-child-changed");continue;}
      Need(names.insert(name).second,"si-skirt-bone-alias");chain.push_back(ids[n]);cloth.push_back(local[n]);}
    Need(chain.size()==30&&ids.size()==36,"si-skirt-source-closure-changed");
    const auto matched=MatchSelection(samples,flags,cloth);std::map<int64_t,int> out;
    for(size_t n=0;n<chain.size();++n)out[chain[n]]=matched[n];
    const double radius=selection.At("maxConnectionDistance").Number();Need(std::isfinite(radius)&&radius>0,"si-skirt-selection-radius");
    for(size_t n=0;n<ids.size();++n)if(!out.count(ids[n])){
      double nearest=1e100;int attribute=-1;
      for(size_t k=0;k<samples.size();++k){const double distance=Distance(samples[k],local[n]);
        if(distance<nearest-1e-6){nearest=distance;attribute=flags[k];}
        else if(std::abs(distance-nearest)<=1e-6)Need(attribute==flags[k],"si-skirt-helper-ambiguous-selection");}
      Need(nearest<radius-1e-5&&attribute==2,"si-skirt-helper-source-selection-changed");out[ids[n]]=attribute;
    }return out;
  }
  std::vector<int> a,b;bool worldOK=false,localOK=false;
  try{a=MatchSelection(samples,flags,world);worldOK=true;}catch(const std::runtime_error &){}
  try{b=MatchSelection(samples,flags,local);localOK=true;}catch(const std::runtime_error &){}
  if(!worldOK&&!localOK) {
    Need(selection.Has("maxConnectionDistance"),"auto-selection-source-and-effective-graph-unresolved");
    b=SpatialSelection(samples,flags,local,selection.At("maxConnectionDistance").Number(),exactDominance);localOK=true;if(spatial)*spatial=true;
  }
  Need(!worldOK||!localOK||a==b,"auto-selection-reference-space-ambiguous");
  const auto &chosen=worldOK?a:b;std::map<int64_t,int> out;
  for(size_t n=0;n<ids.size();++n)out.emplace(ids[n],chosen[n]);return out;
}
struct SourceOwnership {
  struct Proof {int64_t component,bone;int attribute;bool zeroRotationAnchor=false;};
  std::vector<Proof> proofs;
  std::set<int64_t> foreign;
};
inline SourceOwnership SharedSelection(Scene &s,int64_t component,const std::vector<int64_t> &ids,const std::map<int64_t,int> &attrs) {
  SourceOwnership out;std::set<int64_t> own(ids.begin(),ids.end());
  for(const auto &o:s.file.objects)if(o.first!=component&&s.file.Class(o.first)==114) {
    const auto &object=s.file.Get(o.first),&sd=object.At("serializeData");if(!sd.Has("clothType"))continue;
    std::vector<int64_t> roots;for(const auto &v:sd.At("rootBones").List())roots.push_back(v.LocalRef());
    const auto full=s.Branch(roots);std::set<int64_t> related;for(auto b:full)if(own.count(b))related.insert(b);if(related.empty())continue;
    Need(sd.At("clothType").Int()==1,"auto-shared-bone-foreign-cloth-type");
    auto other=EffectiveBranch(s,sd);PrebuildSourceClosure(s,o.first,object.At("serializeData2"),other);std::map<int64_t,int> flags;
    try{const auto &data2=object.At("serializeData2");flags=SourcePrebuildEnabled(data2)?SourcePrebuildAttributes(data2):SourceSelection(s,o.first,data2,other.ids,nullptr,true);SourcePrebuild(s,o.first,data2,other.ids,flags);}
    catch(const std::exception &e){throw std::runtime_error("auto-shared-selection:"+s.Name(o.first)+":"+e.what());}
    for(auto b:related){const int flag=flags.count(b)?flags.at(b):-1;
      const bool anchor=attrs.at(b)==2&&flag==1&&std::find(roots.begin(),roots.end(),b)!=roots.end()&&
          sd.Has("rootRotation")&&sd.At("rootRotation").Number()==0&&sd.Has("connectionMode")&&sd.At("connectionMode").Int()==0;
      out.proofs.push_back({o.first,b,flag,anchor});}
    for(auto b:ids)if(attrs.at(b)==1&&flags.count(b)&&flags.at(b)==2) {
      const auto parent=s.Parent(b);
      Need(own.count(parent)&&attrs.at(parent)==1&&flags.count(parent)&&flags.at(parent)==1,"auto-foreign-branch-attachment-unconfirmed");
      for(auto child:s.Branch({b}))if(own.count(child)) {
        Need(attrs.at(child)>0&&flags.count(child)&&flags.at(child)==2,"auto-foreign-branch-mixed-ownership");out.foreign.insert(child);
      }
    }
  }
  Need(out.proofs.size()<=1024,"auto-ownership-proof-budget");
  for(auto b:out.foreign){int producers=0;for(const auto &p:out.proofs)producers+=p.bone==b&&p.attribute==2;Need(producers==1,"auto-foreign-branch-multiple-producers");}
  for(const auto &p:out.proofs)if(attrs.at(p.bone)==2&&!out.foreign.count(p.bone))Need(p.attribute<=0||p.zeroRotationAnchor,"auto-shared-free-bone");
  return out;
}
inline std::set<int64_t> PassiveSourceLeaves(Scene &s,const std::vector<int64_t> &ids,const std::map<int64_t,int> &attrs) {
  std::set<int64_t> bound,passive,referencedRoots;
  for(const auto &o:s.file.objects)if(s.file.Class(o.first)==137)for(const auto &b:s.file.Get(o.first).At("m_Bones").List())bound.insert(b.LocalRef());
  for(const auto &o:s.file.objects)if(s.file.Class(o.first)==114){const auto &data=s.file.Get(o.first).At("serializeData");if(data.Has("rootBones"))for(const auto &b:data.At("rootBones").List())referencedRoots.insert(b.LocalRef());}
  for(auto id:ids) {
    const auto &t=s.file.Get(id);const auto parent=s.Parent(id);
    if(!attrs.at(id)||!attrs.count(parent)||attrs.at(parent)!=attrs.at(id)||bound.count(id)||referencedRoots.count(id)||!s.children[id].empty())continue;
    const auto &go=s.file.Get(t.At("m_GameObject").LocalRef());if(!go.Has("m_Component"))continue;
    const auto &components=go.At("m_Component").List();bool verified=components.size()==1||components.size()==2,transform=false;
    for(const auto &c:components){const auto object=c.At("component").LocalRef();if(object==id){transform=true;continue;}
      const auto &v=s.file.Get(object);verified&=s.file.Class(object)==114&&v.Has("center")&&v.Has("size");}
    if(!verified||!transform)continue;
    const auto &name=s.Name(id);
    if((s.file.sha==SweetpiePrefab||s.file.sha==MiminoPrefab)&&
        name.find("cloth_")==0&&name.find("_jacket_")!=std::string::npos&&
        name.size()>9&&name.compare(name.size()-9,9,"_collider")==0&&
        name.substr(0,name.size()-9)==s.Name(parent)){passive.insert(id);continue;}
    // The six offset contact handles on Minghe's back coat are not cloth
    // strands. Keep their local offsets and let the owning coat bone carry
    // them; treating them as extra moving branches joins unrelated surfaces.
    if(SourceMinghePrefab(s.file.sha.c_str())) {
      const auto parentName=s.Name(parent);bool contact=false;
      for(const char *side:{"L","R"})for(int row=4;row<=6;++row){
        const auto base=std::string("cloth_")+side+"_coat_d_0"+std::to_string(row)+"_jnt";
        contact|=parentName==base&&name==base+(row==4?"_collider":"_collder");
      }
      if(contact){Need(attrs.at(id)==2&&attrs.at(parent)==2,"minghe-coat-helper-selection-changed");passive.insert(id);continue;}
    }
    if(JsspsiPrefab(s.file.sha.c_str())&&components.size()==2&&
        name.size()>9&&name.compare(name.size()-9,9,"_Collider")==0&&s.Name(parent).find("_skirtA_")!=std::string::npos){
      Need(attrs.at(id)==2&&attrs.at(parent)==2,"si-skirt-helper-not-move-source");passive.insert(id);continue;}
    if(Distance(Vec(t.At("m_LocalPosition")),{0,0,0})<1e-7){passive.insert(id);continue;}
    if(components.size()!=1||attrs.at(id)!=2)continue;
    int continuation=0;
    for(auto child:s.children[parent])if(child!=id&&attrs.count(child)&&attrs.at(child)&&bound.count(child))++continuation;
    if(continuation==1){passive.insert(id);continue;}
    if(continuation)continue;
    const auto grand=s.Parent(parent);if(!grand||!attrs.count(grand))continue;
    const auto p=Transform(s.World(parent),{0,0,0}),incoming=Sub(p,Transform(s.World(grand),{0,0,0}));
    double best=-2,next=-2;int64_t chosen=0;
    for(auto child:s.children[parent])if(attrs.count(child)&&attrs.at(child)) {
      const auto direction=Sub(Transform(s.World(child),{0,0,0}),p);const double length=std::sqrt(Dot(direction,direction)*Dot(incoming,incoming));if(length<1e-10)continue;
      const double cosine=Dot(direction,incoming)/length;if(cosine>best){next=best;best=cosine;chosen=child;}else next=(std::max)(next,cosine);
    }
    if(chosen&&chosen!=id&&best>.98&&best-next>.25)passive.insert(id);
  }
  return passive;
}
}

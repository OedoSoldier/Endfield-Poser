#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>
#include <cmath>
#include <algorithm>

namespace transparent_capture {
struct AlphaStats {size_t clear=0,solid=0,partial=0;};
inline AlphaStats Inspect(const unsigned char *rgba,size_t bytes,int width,int height) {
  if(width<1||height<1||width>8192||height>8192||uint64_t(width)*height>33554432||
     bytes!=uint64_t(width)*height*4||!rgba)throw std::runtime_error("Invalid capture dimensions");
  AlphaStats s;
  for(size_t i=3;i<bytes;i+=4) {
    if(rgba[i]==0)++s.clear;else if(rgba[i]==255)++s.solid;else ++s.partial;
  }
  return s;
}
inline bool Usable(const AlphaStats &s) {
  // Both an actual foreground and a transparent background must exist.
  return s.clear>0&&s.solid+s.partial>0;
}
struct EdgeStats {size_t corrected=0,unresolved=0;};
inline EdgeStats ApplyMatte(std::vector<unsigned char> &scene,const std::vector<unsigned char> &matte,int width,int height) {
  if(scene.size()!=matte.size())throw std::runtime_error("Mismatched colour and matte images");
  if(width<1||height<1||width>8192||height>8192||uint64_t(width)*height>33554432||
     matte.size()!=uint64_t(width)*height*4)throw std::runtime_error("Invalid capture dimensions");
  // Scene RGB already contains background mixed into its AA fringe. Merely
  // replacing alpha leaves a light/coloured halo. Extend foreground RGB into
  // that fringe, while retaining the exact matte and every opaque RGB pixel.
  // Stay inside connected foreground, so colours cannot jump across a gap to
  // another piece of clothing. Bound propagation to eight pixels: this is a
  // local defringe, not an attempt to unmix an entire translucent material.
  int x0=width,y0=height,x1=-1,y1=-1;
  for(int y=0;y<height;++y) {
    const size_t row=size_t(y)*width*4;
    for(int x=0;x<width;++x)if(matte[row+size_t(x)*4+3]) {
      x0=(std::min)(x0,x);y0=(std::min)(y0,y);x1=(std::max)(x1,x);y1=(std::max)(y1,y);
    }
  }
  if(x1<0){std::fill(scene.begin(),scene.end(),0);return {};}
  const int w=x1-x0+1,h=y1-y0+1;
  std::vector<int32_t> owner(size_t(w)*h,-1),queue;
  queue.reserve(size_t(w+h)*4);
  for(int y=0;y<h;++y) {
    const size_t matteRow=size_t(y+y0)*width*4;
    for(int x=0;x<w;++x) {
      if(matte[matteRow+size_t(x+x0)*4+3]!=255)continue;
      const int32_t packed=(y<<16)|x;
      owner[size_t(y)*w+x]=packed;bool border=false;
      for(int dy=-1;dy<=1&&!border;++dy) {
        const int ny=y+dy;if(ny<0||ny>=h)continue;
        const size_t nRow=size_t(ny+y0)*width*4;
        for(int dx=-1;dx<=1;++dx) {
          const int nx=x+dx;if(nx<0||nx>=w)continue;
          const auto a=matte[nRow+size_t(nx+x0)*4+3];if(a>0&&a<255){border=true;break;}
        }
      }
      if(border)queue.push_back(packed);
    }
  }
  size_t begin=0;
  for(int distance=0;distance<8&&begin<queue.size();++distance) {
    const size_t end=queue.size();
    for(;begin<end;++begin) {
      const int32_t packed=queue[begin];
      const int x=packed&0xffff,y=packed>>16;
      const int32_t seed=owner[size_t(y)*w+x];
      for(int dy=-1;dy<=1;++dy) {
        const int ny=y+dy;if(ny<0||ny>=h)continue;
        const size_t nRow=size_t(ny+y0)*width*4;
        const size_t ownerRow=size_t(ny)*w;
        for(int dx=-1;dx<=1;++dx) {
          const int nx=x+dx;if(nx<0||nx>=w)continue;
          const size_t next=ownerRow+nx;
          if(owner[next]>=0||!matte[nRow+size_t(nx+x0)*4+3])continue;
          owner[next]=seed;queue.push_back((ny<<16)|nx);
        }
      }
    }
  }
  EdgeStats stats;
  for(int y=0;y<height;++y) {
    const size_t row=size_t(y)*width*4;
    for(int x=0;x<width;++x) {
      const size_t p=row+size_t(x)*4;const auto a=matte[p+3];
      scene[p+3]=a;
      if(!a){scene[p]=scene[p+1]=scene[p+2]=0;continue;}
      if(a==255)continue;
      const int32_t seed=owner[size_t(y-y0)*w+(x-x0)];
      if(seed<0){++stats.unresolved;continue;}
      const size_t source=(size_t((seed>>16)+y0)*width+((seed&0xffff)+x0))*4;
      for(int c=0;c<3;++c)scene[p+c]=scene[source+c];
      ++stats.corrected;
    }
  }
  return stats;
}
inline bool SameTransform(const float *a,const float *b,size_t count) {
  for(size_t i=0;i<count;++i)if(!std::isfinite(a[i])||!std::isfinite(b[i])||std::abs(a[i]-b[i])>0.0001f)return false;
  return true;
}
inline int UnusedLayer(uint32_t used) {
  for(int i=31;i>=8;--i)if(!(used&(uint32_t(1)<<i)))return i;
  return -1;
}
}

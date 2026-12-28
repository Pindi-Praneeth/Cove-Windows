#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <numeric>
#include <vector>

namespace cove {
// One hub, concentric elliptical guides. Devices are grouped by connection
// status; dense maps scale down only to a usable size. If necessary we extend
// the *same* map vertically, never repeat the hub or drop a device.
struct BtOrbitNode {
    bool inner;
    std::size_t index, ring;
    float x,y,r;
    float HitRadius() const { return r+6.f; } // encloses battery/progress ring
    float Top() const { return y-HitRadius(); }
    float Bottom() const { return y+HitRadius(); }
};
struct BtOrbitRing { float rx,ry; bool inner; };
struct BtOrbitLayout {
    float width=0,height=0,coreX=0,coreY=0,coreR=0;
    std::vector<BtOrbitRing> rings;
    std::vector<BtOrbitNode> nodes;
    bool rotating=false;
};
namespace btmap {
constexpr float pi=3.14159265358979323846f;
inline bool Clear(float x,float y,float r,float X,float Y,float R){
    return std::fabs(x-X)>=r+R+2.f || std::fabs(y-Y)>=r+R+2.f;
}
// A bounded arc-length table puts the angular samples closer to equally
// spaced even on a tall ellipse. Exact hit-box collision checks follow.
inline std::vector<std::array<float,2>> Points(float rx,float ry,std::size_t n,float phase){
    constexpr std::size_t segments=256;
    std::array<float,segments+1> arc{};
    float x=0,y=-ry;
    for(std::size_t i=1;i<=segments;++i){
        const float a=-pi*.5f+2.f*pi*static_cast<float>(i)/static_cast<float>(segments);
        const float X=rx*std::cos(a),Y=ry*std::sin(a);
        arc[i]=arc[i-1]+std::hypot(X-x,Y-y);x=X;y=Y;
    }
    std::vector<std::array<float,2>> out;out.reserve(n);
    for(std::size_t i=0;i<n;++i){
        const float distance=arc.back()*(static_cast<float>(i)+phase)/static_cast<float>(n);
        const auto at=std::lower_bound(arc.begin()+1,arc.end(),distance);
        const std::size_t j=static_cast<std::size_t>(at-arc.begin());
        const float fraction=(distance-arc[j-1])/(std::max)(.001f,arc[j]-arc[j-1]);
        const float a=-pi*.5f+2.f*pi*(static_cast<float>(j-1)+fraction)/static_cast<float>(segments);
        out.push_back({rx*std::cos(a),ry*std::sin(a)});
    }
    return out;
}
inline bool Try(float width,float height,float r,std::size_t connected,std::size_t other,
                unsigned inRings,unsigned outRings,BtOrbitLayout& result){
    BtOrbitLayout b;b.width=width;b.height=height;b.coreX=width*.5f;b.coreY=height*.5f;
    b.coreR=r>=15.f?22.f:18.f;
    const float hit=r+6.f,edge=hit+4.f;
    const float maxX=b.coreX-edge,maxY=b.coreY-edge;
    if(maxX<=0.f||maxY<=0.f)return false;
    const unsigned total=inRings+outRings;
    auto group=[&](std::size_t n,unsigned rings,bool inner,unsigned first){
        std::size_t index=0;
        for(unsigned k=0;k<rings;++k){
            const unsigned remaining=rings-k,ordinal=first+k+1;
            // Keep the first guide clear of the hub rather than spending
            // every additional guide on ever-smaller unusable ellipses.
            const float desired=b.coreR+hit+5.f;
            const float firstX=(std::min)(maxX*.72f,desired),firstY=(std::min)(maxY*.72f,desired);
            const float share=total==1?1.f:static_cast<float>(ordinal-1)/static_cast<float>(total-1);
            const float rx=firstX+(maxX-firstX)*share,ry=firstY+(maxY-firstY)*share;
            // The wider outer guides carry proportionally more devices.
            const unsigned weights=remaining*(2*ordinal+remaining-1)/2;
            const std::size_t wanted=remaining==1?n:(std::max)(std::size_t{1},(n*ordinal)/weights);
            const std::size_t take=(std::min)(wanted,n-(remaining-1));
            const std::size_t ring=b.rings.size();
            b.rings.push_back({rx,ry,inner});
            bool placed=false;
            // Four deterministic phases avoid needless scrolling when badges
            // on adjacent guides can interleave with one another.
            const std::size_t before=b.nodes.size();
            for(float phase:{0.f,.5f,.25f,.75f}){
                if((ordinal%2)==0)phase=std::fmod(phase+.5f,1.f);
                const auto points=Points(rx,ry,take,phase);
                bool valid=true;std::size_t at=index;
                for(const auto& p:points){
                    const float x=b.coreX+p[0],y=b.coreY+p[1];
                    if(!Clear(x,y,hit,b.coreX,b.coreY,b.coreR)){valid=false;break;}
                    for(const auto& prev:b.nodes)if(!Clear(x,y,hit,prev.x,prev.y,prev.HitRadius())){valid=false;break;}
                    if(!valid)break;
                    b.nodes.push_back({inner,at++,ring,x,y,r});
                }
                if(valid){placed=true;index=at;break;}
                b.nodes.resize(before);
            }
            if(!placed)return false;
            n-=take;
        }
        return true;
    };
    if(!group(connected,inRings,true,0)||!group(other,outRings,false,inRings))return false;
    result=std::move(b);return true;
}
// Last-resort low-width/high-density map. Badges occupy spaced positions, up to two opposite sides per vertical
// level on the appropriate ellipse; the scroll height grows
// linearly. This provides a constructive no-overlap guarantee, even when
// there are hundreds of discovered devices or too little viewport width.
inline BtOrbitLayout Tall(float width,float viewport,std::size_t connected,std::size_t other){
    BtOrbitLayout b;b.width=width;b.coreX=width*.5f;b.coreR=18.f;
    constexpr float r=10.f,hit=r+6.f,step=2.f*hit+4.f;
    const float first=b.coreR+hit+6.f;
    const float outerX=(std::max)(2.f,b.coreX-hit-4.f);
    std::size_t usedLevels=0;float lastRy=0.f;
    auto group=[&](std::size_t count,bool inner){
        if(!count)return;
        const float rx=inner&&other?outerX*.62f:outerX;
        const float minX=hit+1.1f;
        // Two badges can share a level only if there is enough room on both
        // sides to preserve the hit gap (including near the ellipse tips).
        const std::size_t perLevel=rx>=minX*1.4f?2:1;
        const std::size_t levels=(count+perLevel-1)/perLevel;
        const float maxY=first+static_cast<float>((usedLevels+levels-1)/2)*step;
        float ry=maxY+6.f;
        if(perLevel==2)ry=(std::max)(ry,maxY/std::sqrt(1.f-minX*minX/(rx*rx))+2.f);
        ry=(std::max)(ry,lastRy+4.f);lastRy=ry;
        const std::size_t ring=b.rings.size();b.rings.push_back({rx,ry,inner});
        for(std::size_t i=0;i<count;++i){
            const std::size_t slot=usedLevels+i/perLevel;
            const float y=(slot%2?1.f:-1.f)*(first+static_cast<float>(slot/2)*step);
            const float sign=perLevel==2?(i%2?1.f:-1.f):(slot%2?1.f:-1.f);
            const float x=sign*rx*std::sqrt((std::max)(0.f,1.f-y*y/(ry*ry)));
            b.nodes.push_back({inner,i,ring,b.coreX+x,y,r});
        }
        usedLevels+=levels;
    };
    group(connected,true);group(other,false);
    b.height=(std::max)(viewport,2.f*(lastRy+hit+8.f));b.coreY=b.height*.5f;
    for(auto& node:b.nodes)node.y+=b.coreY;
    return b;
}
// A rotating arrangement must remain safe at *every* angle. Equal-angle
// slots on concentric, similarly scaled ellipses have the same lower bound
// on center distance as circles with radii equal to the shorter axis. A
// diagonal separation of sqrt(2) times the sum of hit half-widths guarantees
// non-overlapping rectangular hit targets throughout a complete revolution.
inline bool Rotating(float width,float viewport,std::size_t connected,std::size_t other,BtOrbitLayout& result){
    const auto count=connected+other;
    if(count==0||count>200)return false;
    constexpr float diagonal=1.414214f;
    for(float factor:{1.f,1.25f,1.5f})for(float r:{17.f,14.f,10.f}){
        if(count>12&&factor>1.f)continue; // crowded maps must rotate wholly in view or retain stable scroll targets
        const float height=viewport*factor,hit=r+6.f,edge=hit+4.f;
        const float maxX=width*.5f-edge,maxY=height*.5f-edge;
        const float shortAxis=(std::min)(maxX,maxY);
        if(shortAxis<=0.f)continue;
        const float coreR=18.f;
        const auto needed=[&](std::size_t n){
            return n<=1?0.f:diagonal*(2.f*hit+2.f)/(2.f*std::sin(pi/static_cast<float>(n)));
        };
        const float hubGap=diagonal*(coreR+hit+2.f);
        const float between=diagonal*(2.f*hit+2.f);
        const float innerR=connected?(std::max)(hubGap,needed(connected)):0.f;
        const float offset=connected&&other?pi/static_cast<float>(std::lcm(connected,other)):0.f;
        const float cross=(std::max)(0.f,between*between-innerR*innerR*std::sin(offset)*std::sin(offset));
        // Half the common angular spacing interlaces the two groups. Bound
        // their minimum center distance for this phase difference analytically.
        const float outerClear=connected?(std::max)(innerR+hit*.75f,innerR*std::cos(offset)+std::sqrt(cross)):hubGap;
        const float outerR=other?(std::max)(needed(other),outerClear):0.f;
        if((std::max)(innerR,outerR)>shortAxis)continue;
        BtOrbitLayout b;b.width=width;b.height=height;b.coreX=width*.5f;b.coreY=height*.5f;b.coreR=coreR;b.rotating=true;
        const auto group=[&](std::size_t n,float radius,bool inner){
            if(!n)return;
            const float longest=(std::max)(innerR,outerR);
            // Give the outer track the usable extent, without introducing
            // an excessively flat ellipse on unusually wide sheets.
            const float scale=(std::min)(shortAxis/longest,1.35f);
            const float rx=radius*scale*(std::min)(maxX/shortAxis,2.2f),ry=radius*scale*(std::min)(maxY/shortAxis,2.2f);
            const std::size_t ring=b.rings.size();b.rings.push_back({rx,ry,inner});
            for(std::size_t i=0;i<n;++i){
                const float a=-pi*.5f+(inner?0.f:offset)+2.f*pi*static_cast<float>(i)/static_cast<float>(n);
                b.nodes.push_back({inner,i,ring,b.coreX+rx*std::cos(a),b.coreY+ry*std::sin(a),r});
            }
        };
        group(connected,innerR,true);group(other,outerR,false);
        result=std::move(b);return true;
    }
    return false;
}

}
inline BtOrbitLayout LayoutBtOrbit(float width,float viewport,std::size_t connected,std::size_t other){
    // Caller normally supplies at least 100 DIPs; clamp degenerate test inputs
    // so even the fallback never creates an inverted rectangle.
    width=(std::max)(80.f,width);viewport=(std::max)(1.f,viewport);
    const std::size_t n=connected+other;
    if(!n){BtOrbitLayout b;b.width=width;b.height=(std::max)(viewport,44.f);b.coreX=width*.5f;b.coreY=b.height*.5f;b.coreR=18.f;return b;}
    if(n>200)return btmap::Tall(width,viewport,connected,other);
    BtOrbitLayout best;
    if(btmap::Rotating(width,viewport,connected,other,best)&&best.height<=viewport)return best;
    BtOrbitLayout moving=std::move(best);
    // The common case: keep all badges in view, preferring larger glyphs and
    // fewer guides. Then permit modest vertical expansion. The search has a
    // fixed bound; geometry is cached by viewport/counts in the drawing code.
    auto fallback=btmap::Tall(width,viewport,connected,other);
    for(float factor:{1.f,1.3f,1.7f,2.3f,3.2f}){
        const float height=(std::max)(viewport,100.f)*factor;
        if(height>fallback.height+20.f)break;
        for(float r:{20.f,17.f,14.f,10.f}){
            for(unsigned total=1;total<=5;++total){
                if(total>n)break;
                for(unsigned in=0;in<=total;++in){
                    const unsigned out=total-in;
                    if((in==0)!=(connected==0)||(out==0)!=(other==0)||in>connected||out>other)continue;
                    if(btmap::Try(width,height,r,connected,other,in,out,best)){
                        // Never trade a fully visible static arrangement for an expanded
                        // rotating one. The hub guide still animates in the compact map.
                        if(best.height<=viewport)return best;
                        if(moving.rotating&&moving.height<=best.height*1.5f)return moving;
                        return best;
                    }
                }
            }
        }
    }
    if(moving.rotating&&moving.height<=fallback.height*1.5f)return moving;
    return fallback;
}

inline BtOrbitNode OrbitAt(const BtOrbitLayout& layout,const BtOrbitNode& n,float phase){
    if(!layout.rotating||phase==0.f)return n;
    const auto& ring=layout.rings[n.ring];
    const float u=(n.x-layout.coreX)/ring.rx,v=(n.y-layout.coreY)/ring.ry;
    const float c=std::cos(phase),s=std::sin(phase);
    auto out=n;out.x=layout.coreX+ring.rx*(u*c-v*s);out.y=layout.coreY+ring.ry*(u*s+v*c);return out;
}
}

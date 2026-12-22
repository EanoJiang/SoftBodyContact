#pragma once
#include "SoftContactTypes.h"
#include "SoftContactShapeQuery.h"
// Adapted from the supplied HeroBody16 contact solver, C++17.
// 全身 v014，接触数据与 C 接口第 1 版。只依赖 C++17 标准库。长度均为世界毫米。
// 一个角色一个 Solver，静息编号不变。每次 solve 都从输入的当前姿势计算，允许倒放和跳帧。
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>
#ifndef HERO_CONTACT_SERIAL
#include <future>
#endif

namespace SoftMesh {
constexpr int contact_version = 1;
namespace detail {
struct Vec {
    double x = 0, y = 0, z = 0;
    double operator[](int k) const { return k == 0 ? x : k == 1 ? y : z; }
    Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec operator*(double a) const { return {x*a, y*a, z*a}; }
    Vec& operator+=(Vec b) { x += b.x; y += b.y; z += b.z; return *this; }
};
inline Vec read(const double* p) { return {p[0], p[1], p[2]}; }
inline double dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline double norm2(Vec v) { return dot(v,v); }
inline Vec unit(Vec v) { return v * (1.0/std::sqrt(std::max(1.e-24, norm2(v)))); }
inline Vec cross(Vec a, Vec b) {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}
inline double ramp(double t) {
    t = std::clamp(t, 0., 1.);
    return t*t*(3.-2.*t);
}
inline Vec capped(Vec d, double limit) {
    const double d2 = norm2(d);
    // 为写回 Blender 的单精度向量留出两次舍入余量，避免约束边缘出现微小越限。
    const double bound = limit*(1.-2.5e-7);
    return d2 > bound*bound ? d * (bound/std::sqrt(d2)) : d;
}

using Quad = std::array<int,4>;
struct Box {
    Vec lo = {1.e30,1.e30,1.e30}, hi = {-1.e30,-1.e30,-1.e30};
    void add(Vec p) {
        lo = {std::min(p.x,lo.x), std::min(p.y,lo.y), std::min(p.z,lo.z)};
        hi = {std::max(p.x,hi.x), std::max(p.y,hi.y), std::max(p.z,hi.z)};
    }
    double distance2(Vec p) const {
        const double x = std::max(0.,std::max(lo.x-p.x,p.x-hi.x));
        const double y = std::max(0.,std::max(lo.y-p.y,p.y-hi.y));
        const double z = std::max(0.,std::max(lo.z-p.z,p.z-hi.z));
        return x*x + y*y + z*z;
    }
    bool touches(const Box& b) const {
        return lo.x <= b.hi.x && hi.x >= b.lo.x &&
               lo.y <= b.hi.y && hi.y >= b.lo.y &&
               lo.z <= b.hi.z && hi.z >= b.lo.z;
    }
};

// 面树用于最近面查询，点树用于局部施压。按静息位置分组，换姿势仅重算包围盒。
struct Tree {
    struct Node {
        Box box;
        int first, stop, right;
        int cell=-1;
    };
    int leaf = 8;
    std::vector<int> ids;
    std::vector<Node> nodes;

    // 粗块只保留不重复的角点。远离其它肢体时，不更新逐面的盒子和下面的细树。
    struct Cell {
        int root,stop;
        std::vector<int> points;
    };
    std::vector<Cell> cells;
    std::vector<int> upper;
    std::vector<Box> bind;
    std::unique_ptr<std::atomic<int>[]> state;

    /** 按最长轴分片。first、stop 为半开区间，centres 为静息点或面心。返回节点下标。 */
    int build(int first, int stop, const std::vector<Vec>& centres) {
        int k = static_cast<int>(nodes.size());
        nodes.push_back({{}, first, stop, -1});
        if (stop-first > leaf) {
            Box box;
            for (int i=first; i<stop; ++i) box.add(centres[ids[i]]);
            Vec d = box.hi - box.lo;
            int axis = d.y > d.x ? 1 : 0;
            if (d.z > d[axis]) axis = 2;
            int mid = (first+stop)/2;
            std::nth_element(ids.begin()+first, ids.begin()+mid, ids.begin()+stop,
                [&](int a, int b) { return centres[a][axis] < centres[b][axis]; });
            build(first, mid, centres);
            nodes[k].right = build(mid, stop, centres);
        }
        return k;
    }

    /** 从现有静息分组生成粗块，记录所有可能影响边界的角点和静息范围。
     * Args: quad 是原有四边面表，rest 为静息点位。
     * Returns: 无。细树的完整范围保留给精算，跨区四边面不会漏掉另一侧的角点。
     */
    void prepare_cells(const std::vector<Quad>& quad, const std::vector<Vec>& rest) {
        bind.resize(nodes.size());
        for(int k=0;k<int(nodes.size());) {
            auto& top=nodes[k];
            if(top.stop-top.first>56) {
                upper.push_back(k++);
                continue;
            }
            int end=k+1;
            while(end<int(nodes.size()) && nodes[end].first<top.stop) ++end;
            top.cell=int(cells.size());
            cells.push_back({k,end,{}});
            auto& members=cells.back().points;
            for(int j=top.first;j<top.stop;++j)
                for(int i:quad[ids[j]]) members.push_back(i);
            std::sort(members.begin(),members.end());
            members.erase(std::unique(members.begin(),members.end()),members.end());
            for(int i:members) bind[k].add(rest[i]);
            k=end;
        }
        state=std::make_unique<std::atomic<int>[]>(cells.size());
        for(auto it=upper.rbegin();it!=upper.rend();++it) {
            int k=*it;
            bind[k]=bind[k+1];
            bind[k].add(bind[nodes[k].right].lo);
            bind[k].add(bind[nodes[k].right].hi);
        }
    }

    /** 仅在该肢体或共享的边界点移动时刷新外层，精算数据延迟到真正访问时更新。 */
    void refit_cells(const std::vector<Vec>& pos) {
        for(const auto& cell:cells) {
            auto& top=nodes[cell.root];
            Box box;
            for(int i:cell.points) box.add(pos[i]);
            top.box=box;
            state[top.cell].store(0,std::memory_order_relaxed);
        }
        for(auto it=upper.rbegin();it!=upper.rend();++it) {
            int k=*it;
            Box box=nodes[k+1].box;
            box.add(nodes[nodes[k].right].box.lo);
            box.add(nodes[nodes[k].right].box.hi);
            nodes[k].box=box;
        }
    }

    /** 用本帧位置自底向上更新包围盒。bounds 为空时，叶节点直接引用顶点。 */
    void refit(const std::vector<Vec>& pos, const std::vector<Box>* bounds) {
        for (int k=static_cast<int>(nodes.size())-1; k>=0; --k) {
            Node& node = nodes[k];
            Box box;
            if (node.right < 0) {
                for (int j=node.first; j<node.stop; ++j) {
                    if (bounds) {
                        const auto& f=(*bounds)[ids[j]];
                        box.add(f.lo); box.add(f.hi);
                    } else {
                        box.add(pos[ids[j]]);
                    }
                }
            } else {
                box = nodes[k+1].box;
                box.add(nodes[node.right].box.lo);
                box.add(nodes[node.right].box.hi);
            }
            node.box = box;
        }
    }
};

struct Hit {
    double d2;
    int tri = -1;
    Vec point, bary;
};

/** 将 p 投到三角形。面外改取最近边，保留重心权重供法线及材料插值。 */
inline void nearest_triangle(Vec p, Vec a, Vec b, Vec c, int tri, Hit& best) {
    Vec ab = b-a, ac = c-a, ap = p-a;
    double aa = norm2(ab), cc = norm2(ac), abac = dot(ab,ac);
    double u = dot(ab,ap), v = dot(ac,ap), det = aa*cc - abac*abac;
    double wb = cc*u - abac*v, wc = aa*v - abac*u;
    auto consider = [&](Vec q, Vec w) {
        double d2 = norm2(p-q);
        if (d2 < best.d2 || (d2 == best.d2 && tri < best.tri)) best = {d2, tri, q, w};
    };
    if (det > 1.e-16 && wb >= 0 && wc >= 0 && wb+wc <= det) {
        wb /= det;
        wc /= det;
        consider(a + ab*wb + ac*wc, {1.-wb-wc, wb, wc});
    } else {
        double b1 = std::clamp(u/std::max(aa,1.e-16), 0., 1.);
        double c1 = std::clamp(v/std::max(cc,1.e-16), 0., 1.);
        double c2 = std::clamp(dot(p-b,c-b)/std::max(norm2(c-b),1.e-16), 0., 1.);
        consider(a+ab*b1, {1.-b1,b1,0});
        consider(a+ac*c1, {1.-c1,0,c1});
        consider(b+(c-b)*c2, {0,1.-c2,c2});
    }
}

// 分开同侧连续肢段与可互相接触的部位。点的材料分区比查询分区更细。
inline int sector(int region) {
    if (region < 6) return region == 0 ? 0 : 1;
    int j = (region-6)%11;
    return 2 + ((region-6)/11)*6 + (j < 2 ? j : j <= 7 ? 2 : j-5);
}
inline int family(int g) { return g < 2 ? 0 : 1+(g-2)/3; }
inline int kind(int g) { return g < 2 ? g : 2+(g-2)%6; }
inline bool allowed(int a, int b) {
    // 上臂与前臂、同手握拳、膝窝等连续折根由原绑定控制。手碰上臂仍独立参与。
    return family(a) != family(b) || std::abs(a-b) == 2;
}
/** 只在建表时展开允许接触的身体组合。保留正反两个方向，因为允许的查找半径不同。 */
struct Link {
    int a,b;
    unsigned needs;
    double radius2,spacing2;
    bool thigh;
};

inline bool digit(int r) { return r >= 6 && (r-6)%11 >= 3 && (r-6)%11 <= 7; }
constexpr double reach[] = {34.,55.,31.,24.,10.,46.,30.,15.};
constexpr double width[] = {9.0,15.,10.5,9.2,6.1,14.0,11.,7.0};

/** 根据静息距离排除关节内折。旧胸腿解算覆盖同侧大腿前上表面，跨侧或更低处仍受理。 */
inline double guard(int a, int b, Vec p, Vec q, double scale) {
    if (a > b) { std::swap(a,b); std::swap(p,q); }
    double minSpacing = 30., fade = 25.;
    if (a == 0) { minSpacing = 85.; fade = 45.; }
    if (a == 1 && kind(b) == 2) { minSpacing = 120.; fade = 60.; }
    if (a == 1 && kind(b) == 5) {
        minSpacing = 177.; fade = 55.;
        if(scale>0.) return ramp((std::sqrt(norm2(p-q))/scale-minSpacing)/fade);
        const double side = b == 5 ? p.x : -p.x;
        double reserved = ramp((side+15.)/30.) * ramp((22.-p.y)/32.) * ramp((37.-q.y)/40.)
                        * ramp((q.z-558.)/39.);
        return (1.-reserved) * ramp((std::sqrt(norm2(p-q))-minSpacing)/fade);
    }
    // 臀下缘与本侧小腿远端已经由深折辅助骨共同承压。越过中线、膝旁和外来按压保留。
    if(!scale && a==1 && kind(b)==6){
        const double x=b==6?p.x:-p.x;
        const double covered=ramp((x+4.)/31.)*ramp((1010.-p.z)/67.)*ramp((p.y-10.)/37.)
            *ramp((346.-q.z)/94.)*ramp((q.y-29.)/29.);
        return (1.-.955*covered)*ramp((std::sqrt(norm2(p-q))-minSpacing)/fade);
    }
    if (family(a) == family(b)) { minSpacing = 115.; fade = 45.; }
    if (a > 1 && b > 1 && kind(a) >= 5 && kind(b) >= 5) { minSpacing = 9.; fade = 24.; }
    return ramp((std::sqrt(norm2(p-q))/(scale?scale:1.)-minSpacing)/fade);
}

/** 硬度上升时局部顺应性递减，韧性越高越向外传力。零极限和完全坚硬等同固定点。 */
inline double compliance(Vec m) {
    return m.z > 0. ? (1.-m.x)*(1.-m.x)/(.7+.6*m.y) : 0.;
}
inline double sigma(int r, double toughness, double depth) {
    double s = digit(r) ? 4.1 : width[kind(sector(r))];
    return s * (.70+.65*toughness) + .17*std::min(depth, 15.);
}

/** 小面积按压以局部压深和韧性决定作用宽度，单位毫米。 */
inline double pointWidth(double toughness, double depth) {
    return (5.8+.29*std::min(depth,15.))*(.67+.78*toughness);
}

/** 中心曲率近似高斯，外圈斜率连续地归零。 */
inline double compact(double r2) {
    double u = std::max(0.,1.-r2/8.);
    return u*u*u*u;
}

/** 复用施压表面已有的材料宽度。宽肢段刚接触时可能只命中一个点，
 * 此时仍应按面接触处理。小于 6.5 mm 使用点按候选，9 mm 起保留原分布。
 */
inline double probeWeight(int region, double toughness) {
    return ramp((9.-sigma(region,toughness,0.))/2.5);
}

struct Load {
    Vec dir;
    double weight = 0, peak = 0, rim = 0;
    bool external=false;
    // 多根手指在同一处不能按采样密度反复叠加位移。取最大压量，用三次权重融合方向。
    void add(Vec axis, double pressure) {
        double w = pressure*pressure*pressure;
        dir += axis*w;
        weight += w;
        peak = std::max(pressure, peak);
    }
};
} // namespace detail

/** 以静息编号的固定稀疏表插值坐标、位移或其他连续量。
 * Args:
 *   cols 为列数，count 为非零项数。非零项的输出行 i、输入行 j 和系数 w 取自 subdivision.npz。
 *   src 为 15095×cols 数组，dst 为另一个 60326×cols 数组。
 * Returns:
 *   成功返回 0，输入缺失或下标超界返回负值。
 */
inline int subdivide(int cols,int count,const int* i,const int* j,const double* w,
                     const double* src,double* dst) {
    if (cols<=0 || count<=0 || !i || !j || !w || !src || !dst) return -1;
    std::fill(dst,dst+60326*static_cast<size_t>(cols),0.);
    for (int k=0;k<count;++k) {
        if (static_cast<unsigned>(i[k])>=60326u || static_cast<unsigned>(j[k])>=15095u) return -2;
        double* out = dst + static_cast<size_t>(cols)*i[k];
        const double* in = src + static_cast<size_t>(cols)*j[k];
        if (cols==3) {
            out[0] += w[k]*in[0];
            out[1] += w[k]*in[1];
            out[2] += w[k]*in[2];
        } else {
            for (int c=0;c<cols;++c) out[c] += w[k]*in[c];
        }
    }
    return 0;
}

/** 全身接触求解器。所有二维数组均为 C 行主序，点坐标与限幅单位为毫米。 */
class Solver {
    using Vec = detail::Vec;
    using Quad = detail::Quad;
    using Tree = detail::Tree;
    using Hit = detail::Hit;
    int n;
    std::vector<Vec> rest, mat, pos, normal, base, extra, neighbour;
    std::vector<double> mobility, attenuation, reduction, degree;
    std::vector<int> region;
    std::vector<Quad> faces;
    std::vector<detail::Load> loads;
    std::vector<detail::Box> faceBounds;

    std::vector<detail::Link> links;
    std::vector<int> incidentStart, incident;
    std::unique_ptr<std::atomic<int>[]> normalState;
    double heightScale=0.;
    struct Support { int i; Vec axis; double depth, limit; };
    std::vector<Support> supports;
    int cycle=0;
    bool hadPrior=false;
    unsigned pendingMoved=0x3fffu;
    bool baselineReady=false;

    /** 按原面号顺序求一个点的朝向。跨区共用的点只发布一次，四个查询线程可同时读取。 */
    Vec direction(int i) {
        using namespace detail;
        auto& status=normalState[i];
        int age=status.load(std::memory_order_acquire);
        if(age==cycle) return normal[i];
        if(age!=-cycle && status.compare_exchange_strong(age,-cycle,std::memory_order_acq_rel)) {
            Vec sum;
            for(int k=incidentStart[i]; k<incidentStart[i+1]; ++k) {
                const Quad& q=faces[incident[k]];
                sum+=cross(pos[q[2]]-pos[q[0]],pos[q[3]]-pos[q[1]]);
            }
            normal[i]=unit(sum);
            status.store(cycle,std::memory_order_release);
        } else {
            while(status.load(std::memory_order_acquire)!=cycle) {}
        }
        return normal[i];
    }

    // 上臂内缘与胸壁的静息距离不足全身搜索的安全半径。单独检查同侧相向表面，
    // 按材料分力，并且把总位移送回全身公用的上限和四边面保护。
    struct Socket {
        std::vector<int> arm,wall;
        struct Pressure {
            double peak=0.;
            Vec axis;
            void add(double amount,Vec n) {
                peak=std::max(peak,amount);
                const double a=amount*amount;
                axis+=n*(a*a);
            }
        };
        std::vector<Pressure> onArm,onWall;
        std::vector<detail::Box> boxes,bands;
    };
    std::array<Socket,2> sockets;

    /** 对同一腋窝内两片已相向的皮肤分配压力。
     * Args: s 为单侧静息分区，extra 已含其他接触。每个样本仅在正侧相向时生效。
     * Returns: 有效近贴点对数量。压力直接合并进 extra。
     */
    int innerArm(Socket& s) {
        using namespace detail;
        constexpr size_t block=16;
        const auto& a=s.arm;
        const auto& b=s.wall;
        if(a.empty()||b.empty())return 0;
        const auto at=[&](int i){return pos[i]+extra[i];};
        s.onArm.assign(a.size(),{});s.onWall.assign(b.size(),{});
        s.boxes.assign((b.size()+block-1)/block,{});
        for(size_t l=0;l<b.size();++l)s.boxes[l/block].add(at(b[l]));
        // 先排除整条胸壁。带内沿用原 16 点分组及原顺序，不改变压力峰值和混合方向。
        constexpr size_t stride=8;
        s.bands.assign((s.boxes.size()+stride-1)/stride,{});
        for(size_t l=0;l<s.boxes.size();++l) {
            s.bands[l/stride].add(s.boxes[l].lo);
            s.bands[l/stride].add(s.boxes[l].hi);
        }
        int hits=0;
        for(size_t k=0;k<a.size();++k) {
            int i=a[k];
            Vec arm=at(i);
            for(size_t slot=0;slot<s.boxes.size();++slot) {
                if(slot%stride==0 && s.bands[slot/stride].distance2(arm)>=256.) {
                    slot+=stride-1;
                    continue;
                }
                if(s.boxes[slot].distance2(arm)>=256.)continue;
                for(size_t l=slot*block;l<std::min((slot+1)*block,b.size());++l) {
                    int j=b[l];
                    Vec sep=arm-at(j);
                    double square=norm2(sep);
                    if(square>=256.)continue;
                    double opposed=ramp((-.14-dot(direction(i),direction(j)))/.52);
                    if(opposed<=0.)continue;
                    Vec axis=unit(normal[j]-normal[i]);
                    double gap=dot(sep,axis);
                    // 贴点越错开，推算的受力深度越小。相邻边及已由远距离接触覆盖的位置渐退。
                    double r=std::sqrt(norm2(rest[i]-rest[j]));
                    double local=ramp((r-10.)/11.)*(1.-ramp((r-149.)/26.));
                    double d=(-2.25-gap-.014*(square-gap*gap))*opposed*local*ramp((256.-square)/139.);
                    if(d<=.002)continue;
                    double left=std::sqrt(mobility[i]),right=std::sqrt(mobility[j]);
                    if(left+right<=0.)continue;
                    double gain=1.12*d*ramp((d-.002)/.09)/(left+right);
                    s.onArm[k].add(gain*left,axis);
                    s.onWall[l].add(gain*right,axis*(-1.));
                    ++hits;
                }
            }
        }
        if(!hits)return 0;
        // 单一测点在密集网格上可能命中多次。取峰值并以四次权重混合方向，防止主接触点换边时晃动。
        auto spread=[&](const std::vector<int>& ids,std::vector<Socket::Pressure>& in) {
            std::vector<size_t> active;
            for(size_t k=0;k<ids.size();++k)if(in[k].peak>0.) {
                in[k].axis=unit(in[k].axis);active.push_back(k);
            }
            for(int i:ids) {
                if(mobility[i]<=0.)continue;
                Vec point=at(i);
                Socket::Pressure field;
                Vec outward{};
                bool loaded=false;
                for(size_t k:active) {
                    int j=ids[k];
                    double d2=norm2(rest[i]-rest[j]);
                    if(d2>=47.*47.)continue;
                    if(!loaded) {outward=direction(i);loaded=true;}
                    double f=ramp((.06-dot(outward,in[k].axis))/.71);
                    f*=1.-ramp((std::sqrt(d2)-23.)/24.);
                    if(f<=0.)continue;
                    field.add(in[k].peak*f*std::exp(-norm2(point-at(j))/450.),in[k].axis);
                }
                neighbour[i]=unit(field.axis)*(field.peak*ramp(std::sqrt(mobility[i])/.24));
            }
            // 同一壁全部算完再写回，保证与点序和播放方向无关。
            for(int i:ids)if(mobility[i]>0.)
                extra[i]=capped(base[i]+extra[i]+neighbour[i],mat[i].z)-base[i];
        };
#ifndef HERO_CONTACT_SERIAL
        if(hits>300) {
            auto task=std::async([&]{spread(a,s.onArm);});
            spread(b,s.onWall);
            task.get();
            return hits;
        }
#endif
        spread(a,s.onArm);
        spread(b,s.onWall);
        return hits;
    }

    /** 左右接触带不共享点。一级时分开处理两个腋窝，原网直接顺序算。 */
    int bothSockets() {
#ifndef HERO_CONTACT_SERIAL
        if(n>=30000) {
            auto left=std::async([&]{return innerArm(sockets[0]);});
            int right=innerArm(sockets[1]);
            return left.get()+right;
        }
#endif
        return innerArm(sockets[0])+innerArm(sockets[1]);
    }

    struct Patch {
        Vec center, bind, axis;
        int region;
        double pressure, invWidth, centerFlex;
        double focus = 0.;
        bool external=false;
    };
    // 先收齐有压力的样本，再判断同一对肢体是否已深穿到对方中线附近。
    struct Contact {
        int part,group;
        Patch data;
        int probe = -1, source = -1, faceId = -1;
        double compactWidth = 0., compactPressure = 0., localWeight = 0.;
    };
    std::vector<Contact> pairs;
    struct Query {int i,source,target; Hit hit;};
    // 每组只复用位置、目标表面及其法线邻域都完全未变的最近点。材料压力始终用当前值重算。
    std::array<std::vector<Query>,14*14> queries;
    struct Batch { Query* begin; Query* end; };
    std::vector<Batch> batches;
    std::array<unsigned,14> targetMask{}, normalMask{};
    std::array<detail::Box,14> bounds;
    bool firstSolve=true;

    /** 只拆分互不依赖的最近点查询及受力点，顺序归并仍在调用线程。
     * Args: split 指工作量是否值得分片，work 收到当前分片和总片数。
     * Returns: 所有任务完成后返回。引擎自带任务系统时可定义 HERO_CONTACT_SERIAL。
     */
    template<class F> void dispatch([[maybe_unused]] bool split, F work) {
#ifndef HERO_CONTACT_SERIAL
        if (split) {
            auto a=std::async(work,1,4);
            auto b=std::async(work,2,4);
            auto c=std::async(work,3,4);
            work(0,4);
            a.get(); b.get(); c.get();
            return;
        }
#endif
        work(0,1);
    }

    // 记录这一帧确实收到压力的点。每个点只在所属的受力点树叶写入，不跨线程抢写。
    std::vector<int> activeFaces,affected;
    std::array<std::vector<int>,4> lanePoints;
    std::vector<unsigned char> marked,faceSeen;
    void touch(int i,std::vector<int>& list) {
        if(marked[i])return;
        marked[i]=1;
        list.push_back(i);
    }
    std::array<double,26> depthByPair{};
    std::array<Tree, 14> surfaces;
    std::array<Tree, 5> points;
    std::array<std::vector<int>, 14> samples;

    /** 保守筛查。只有全部可能到达的目标块都处在原有折根保护范围，才能排除此点。
     * Args: tree 的静息盒包括跨区四角。link 中的两个距离分别用于现姿和静息。
     * Returns: 可能受压时返回 true。即便当前块受保护，也不从后续真正的最近面搜索中删掉它。
     */
    bool possible(const Tree& tree,int k,int i,const detail::Link& link) const {
        using namespace detail;
        const auto& node=tree.nodes[k];
        if(node.box.distance2(pos[i])>link.radius2) return false;
        const Box& box=tree.bind[k];
        Vec p=rest[i];
        Vec d={std::max(box.hi.x-p.x,p.x-box.lo.x),
               std::max(box.hi.y-p.y,p.y-box.lo.y),
               std::max(box.hi.z-p.z,p.z-box.lo.z)};
        if(norm2(d)<link.spacing2) return false;
        if(link.thigh) {
            // 与 guard 同源。只有整块落在旧腹腿压力已完全覆盖的一面，才可排除。
            const bool torso=link.a==1;
            const bool left=link.a==5 || link.b==5;
            double lateral=torso ? (left?p.x:-p.x) : (left?box.lo.x:-box.hi.x);
            if(lateral>15.001 && (torso?p.y:box.hi.y)<-10.001 &&
               (torso?box.hi.y:p.y)<-3.001 && (torso?box.lo.z:p.z)>597.001) return false;
        }
        return node.cell>=0 || possible(tree,k+1,i,link) || possible(tree,node.right,i,link);
    }

    /** 首次进入某一粗块时生成精细包围盒，关节交界面保持唯一归属。 */
    void refine(Tree& tree,int id) {
        using namespace detail;
        auto& state=tree.state[id];
        int expected=0;
        if(!state.compare_exchange_strong(expected,1,std::memory_order_acq_rel)) {
            while(state.load(std::memory_order_acquire)!=2) {}
            return;
        }
        const auto& cell=tree.cells[id];
        const auto& root=tree.nodes[cell.root];
        for(int j=root.first;j<root.stop;++j) {
            int f=tree.ids[j];
            Box box;
            for(int i:faces[f]) box.add(pos[i]);
            faceBounds[f]=box;
        }
        // 粗盒在所有工作线程间共享，不能在这里重复写它。
        for(int k=cell.stop-1;k>cell.root;--k) {
            auto& b=tree.nodes[k];
            Box box;
            if(b.right<0) {
                for(int j=b.first;j<b.stop;++j) {
                    const auto& f=faceBounds[tree.ids[j]];
                    box.add(f.lo);box.add(f.hi);
                }
            } else {
                box=tree.nodes[k+1].box;
                box.add(tree.nodes[b.right].box.lo);
                box.add(tree.nodes[b.right].box.hi);
            }
            b.box=box;
        }
        state.store(2,std::memory_order_release);
    }

    /** 在指定目标肢段的面树中搜索。先查较近的子树，以当前最短距离剪枝。 */
    void nearest(Tree& tree, int node, Vec p, Hit& best) {
        const auto& b = tree.nodes[node];
        if (b.cell>=0 && tree.state[b.cell].load(std::memory_order_acquire)!=2)
            refine(tree,b.cell);
        if (b.right < 0) {
            for (int j=b.first; j<b.stop; ++j) {
                const int f = tree.ids[j];
                if (faceBounds[f].distance2(p) > best.d2) continue;
                const Quad& q = faces[f];
                detail::nearest_triangle(p,pos[q[0]],pos[q[1]],pos[q[2]],2*f,best);
                if(q[2]!=q[3]) detail::nearest_triangle(p,pos[q[0]],pos[q[2]],pos[q[3]],2*f+1,best);
            }
            return;
        }
        int a=node+1, c=b.right;
        double d1=tree.nodes[a].box.distance2(p), d2=tree.nodes[c].box.distance2(p);
        if (d1 > d2) { std::swap(a,c); std::swap(d1,d2); }
        if (d1 <= best.d2) nearest(tree,a,p,best);
        if (d2 <= best.d2) nearest(tree,c,p,best);
    }

    /** 沿同一片体表把压力扩散到邻近点，保留侧向展宽和外圈很浅的回鼓。 */
    void spread(const Tree& tree, int node, const Patch& patch, int lane, int lanes) {
        using namespace detail;
        const auto& box = tree.nodes[node];
        const double inv = patch.invWidth, inv2 = inv*inv;
        if (box.box.distance2(patch.center)*inv2 >= 12.25) return;
        // 整片点都归同一个线程。即便叶跨越分片边界，也只让起点对应的线程处理整叶。
        if (lanes>1 && (box.right<0 || box.first/64==(box.stop-1)/64) && (box.first/64)%lanes!=lane) return;
        if (box.right >= 0) {
            spread(tree, node+1, patch, lane, lanes);
            spread(tree, box.right, patch, lane, lanes);
            return;
        }
        for (int j=box.first; j<box.stop; ++j) {
            int i = tree.ids[j];
            Vec d = pos[i]-patch.center;
            double r2 = norm2(d)*inv2;
            if (r2 >= 12.25 || mobility[i] == 0.) continue;
            if (patch.region != region[i] && digit(patch.region) && digit(region[i])) continue;
            // 仅世界距离够近时，同一只手两指或折叠两面会互相拖动，再按静息距离和朝向裁剪。
            double cos = dot(direction(i),patch.axis);
            if(patch.external && cos<=.05)continue;
            double face = ramp((cos-.05)/.56);
            const Vec dr=rest[i]-patch.bind;
            double local = ramp((31.-norm2(dr)*inv2)/12.);
            // 静息肌束随点序携带，轴向和横向距离分开。转臂后长轴也随之转动。
            int muscle=kind(sector(patch.region));
            if (muscle==2 || muscle==3 || muscle==5 || muscle==6){
                const double s=patch.region<17?1.:-1.;
                const Vec fiber=muscle==2 ? Vec{.46873*s,.02909,-.88286} :
                    muscle==3 ? Vec{.519*s,-.128,-.845} :
                    muscle==5 ? Vec{-.04481*s,-.04533,-.99797} : Vec{-.055*s,.09,-.9944};
                const double u=dot(fiber,dr)*inv;
                const double side=std::max(0.,norm2(dr)*inv2-u*u);
                if(muscle==2 || muscle==3){
                    r2+=.32*u*u+(muscle==2?2.40:3.25)*side;
                    local*=muscle==2?.72:.63;
                }else{
                    r2+=.09*u*u+(muscle==5?.50:1.20)*side;
                    local*=muscle==5?.94:.83;
                }
                if(r2>=12.25)continue;
            }
            double factor = std::min(1.25, mobility[i]/patch.centerFlex);
            if (local == 0. || cos <= -.78) continue;
            touch(i,lanePoints[lane]);
            loads[i].external|=patch.external;
            double force = patch.pressure * factor * local * std::exp(-.5*r2) * ramp((12.25-r2)/4.);
            // 点按的浅层回鼓也要随压斑一起收窄，避免在远处留下第二圈浅坑。
            if (patch.focus > 0.)
                force = (1.-patch.focus)*force+patch.focus*patch.pressure*factor*local*compact(r2);
            // 被挤开的软组织向接触斑周围和两侧展宽。与正面受压分开取峰，防止多指重复叠加。
            if (mat[i].x < .75) {
                int type = kind(sector(region[i]));
                double recovery = type == 2 || type == 3 ? .11 : type == 1 ? .047 : .062;
                double rim = force*r2*r2*recovery*ramp((cos+.78)/.95)*ramp((.75-mat[i].x)/.25);
                loads[i].rim = std::max(loads[i].rim,rim*(1.-.60*patch.focus));
            }
            if (face == 0.) continue;
            double w = force*face;
            Vec tangent = (d - patch.axis*dot(patch.axis,d))*inv;
            Vec dir = patch.axis*(-.80+.011*r2*r2*(1.-patch.focus)) - normal[i]*.20 + tangent*(.14-.14*patch.focus);
            loads[i].add(dir, w);
        }
    }

    /** 从实测面间距分配本次接触的双方压量。返回 1 表示局部确有受压。 */
    int press(int i, int a, int b, const Hit& hit) {
        using namespace detail;
        const Quad& q = faces[hit.tri/2];
        int k = hit.tri%2;
        int x = q[0], y = q[k+1], z = q[k+2];
        const Vec t = hit.bary;
        auto mix = [&](const std::vector<Vec>& v) { return v[x]*t.x + v[y]*t.y + v[z]*t.z; };
        Vec nt = unit(direction(x)*t.x+direction(y)*t.y+direction(z)*t.z);
        double signedDepth = dot(hit.point-pos[i], nt);
        // 拥抱和深屈先允许少量叠合。越过这段余量之后才分配额外压力。
        const int ka=kind(a),kb=kind(b);
        const bool hug=(ka==1&&(kb==2||kb==3)) || (kb==1&&(ka==2||ka==3));
        const bool leg=(ka==1||ka>=5) && (kb==1||kb>=5);
        const double slack=hug?2.75:leg?3.5:(ka==4||kb==4)?.68:1.25;
        if (signedDepth <= slack) return 0;
        double dist = std::sqrt(hit.d2);
        double against = ramp((.16-dot(direction(i),nt))/.63);
        double facing = ramp((signedDepth/dist-.57)/.32);
        if (against == 0. || facing == 0.) return 0;
        Vec bind = mix(rest);
        double safe = guard(a,b,rest[i],bind,heightScale);
        double rangeFactor = ramp((1.-dist/reach[kind(b)])/.28);
        // 侧身夹臂时，躯干可能已经深入上臂中轴。该方向先退让，保留手臂朝躯干的可靠接触。
        if (kind(a)==1 && (kind(b)==2 || kind(b)==3))
            rangeFactor *= ramp((.80-dist/reach[kind(b)])/.36);
        double depth = (signedDepth-slack)*ramp((signedDepth-slack)/.60)*safe*rangeFactor*against*facing;
        if (depth < 1.e-7) return 0;
        // 肢段交界属于同一张皮，不能把腕根、肘或膝的分区边缘误当成独立的接触面。
        if (family(a)!=family(b)) {
            for (int nearby: {b-1,b+1}) {
                if (nearby<0 || nearby>=14 || family(nearby)!=family(b)) continue;
                auto& adjacent = surfaces[nearby];
                if (adjacent.nodes[0].box.distance2(pos[i]) >= hit.d2) continue;
                Hit other{hit.d2};
                nearest(adjacent,0,pos[i],other);
                if (other.tri >= 0) {
                    double share = 1.-ramp((dist-std::sqrt(other.d2))/(1.5+.08*dist));
                    safe *= share;
                    depth *= share;
                }
            }
        }
        if (depth < 1.e-7) return 0;
        // 两段长肢体已经穿过中心时，最近面会换边。此时逐渐退让，避免身体两侧突然鼓进鼓出。
        int group = 5*std::min(family(a),family(b))+std::max(family(a),family(b));
        if (kind(a)==4 && kind(b)==4) {
            group = 25;
            depthByPair[group] = std::max(depthByPair[group],signedDepth*safe*facing*against/7.);
        } else if (kind(a)==4 || kind(b)==4) {
            group = -1;
            double gainHand = (kind(a)==4 && (kind(b)==2 || kind(b)==3)) ? .075 : .05;
            depth *= 1.+gainHand*ramp((depth-1.)/7.);
        } else {
            depthByPair[group] = std::max(depthByPair[group],signedDepth*safe*facing*against/17.);
        }
        Vec targetMat = mix(mat);
        double src = mobility[i], dst = compliance(targetMat), budget = depth/(src+dst+.008);
        // 一侧触及上限后，优先由另一侧还能变形的组织承接余量。剩余穿入不允许突破硬限。
        double srcLoad = budget*src, dstLoad = budget*dst;
        double toSource = std::max(0.,dstLoad-targetMat.z);
        double toTarget = std::max(0.,srcLoad-mat[i].z);
        srcLoad += toSource * src/(src+.008);
        dstLoad += toTarget * dst/(dst+.008);
        const int anchor = t.x >= std::max(t.y,t.z) ? x : t.y >= t.z ? y : z;
        if (src > 0.) {
            double s = sigma(region[i], mat[i].y, depth);
            pairs.push_back({family(a),group,{pos[i],rest[i],normal[i],region[i],srcLoad,1./s,src}});
            const double localWeight = region[i]==3 ? probeWeight(region[anchor],targetMat.y) : 0.;
            if (localWeight>0.) {
                Contact& c = pairs.back();
                c.probe = b;
                c.localWeight = localWeight;
                c.compactWidth = pointWidth(mat[i].y,depth);
                c.compactPressure = srcLoad;
            }
        }
        if (dst > 0.) {
            int r = region[anchor];
            double s = sigma(r,targetMat.y,depth);
            // 腹部网格较稀，指尖可能恰好落在面心。按重心权重补偿采样损失，限制额外增益。
            auto fall = [&](int j) { return std::exp(-.5*norm2(pos[j]-hit.point)/(s*s)); };
            double gain = 1./std::max(.78, t.x*fall(x) + t.y*fall(y) + t.z*fall(z));
            pairs.push_back({family(b),group,{hit.point,bind,nt,r,dstLoad*gain,1./s,dst}});
            // 跨腹壁和胸臀的交界按三角形内的实际腹壁占比渐变。
            const double abdomen = (region[x]==3 ? t.x : 0.)+(region[y]==3 ? t.y : 0.)+(region[z]==3 ? t.z : 0.);
            const double localWeight = abdomen>0. ? abdomen*probeWeight(region[i],mat[i].y) : 0.;
            if (localWeight>0.) {
                Contact& c = pairs.back();
                c.probe = a;
                c.localWeight = localWeight;
                c.source = i;
                c.faceId = hit.tri/2;
                // 按三角形内采样距离补偿低模支撑。6 mm 以内按原宽度取样。
                Vec d2{norm2(pos[x]-hit.point),norm2(pos[y]-hit.point),norm2(pos[z]-hit.point)};
                double spot = pointWidth(targetMat.y,depth);
                double sample = dot(t,d2);
                s = std::sqrt(spot*spot+(.24+.32*ramp((depth-1.)/4.))*std::max(0.,sample-36.));
                auto support = [&](double dist2) {return compact(dist2/(s*s));};
                c.compactWidth = s;
                double coverage=t.x*support(d2.x)+t.y*support(d2.y)+t.z*support(d2.z);
                // 面内采样距离在 8 到 12 mm 之间过渡，稀疏处晚些减小中心补偿。
                double sparse=ramp((sample-64.)/80.);
                double gainPoint=(1.-.04*ramp((depth-1.-6.*sparse)/5.))/std::max(.34,coverage);
                c.compactPressure = dstLoad*gainPoint;
            }
        }
        return src+dst > 0. ? 1 : 0;
    }

    /** 只复查小压斑直接命中的四边面。引擎可能取另一条对角线，
     * 用两种划分计算有限的剩余穿入修正，按角点取峰，保留逐点材料和位移上限。
     */
    bool support() {
        using namespace detail;
        std::fill(attenuation.begin(),attenuation.end(),0.);
        bool changed=false;
        for (const Contact& c : pairs) {
            const Patch& p = c.data;
            if (c.source < 0 || p.focus == 0.) continue;
            const Quad& q = faces[c.faceId];
            Vec x = pos[c.source]+extra[c.source];
            for (int j=0;j<4;++j) {
                const int a=q[j], b=q[(j+1)%4], h=q[(j+2)%4];
                Vec s=pos[a]+extra[a], u=pos[b]+extra[b]-s, v=pos[h]+extra[h]-s;
                Vec axis=cross(u,v);
                double area2=norm2(axis);
                if (area2<1.e-16) continue;
                double gap=dot(s-x,axis)/std::sqrt(area2)-.08;
                if (gap<=0.) continue;
                double wb=dot(cross(x-s,v),axis)/area2, wc=dot(cross(u,x-s),axis)/area2;
                Vec w{1.-wb-wc,wb,wc};
                // 投影滑出三角形时逐渐退回，避免切换最近面时产生突变。
                double fade=ramp(1.+std::min({w.x,w.y,w.z})*8.);
                if (fade==0.) continue;
                changed=true;
                // 只补足余深，最多取这一处原压力的 22%。同角收到多次压力仍取峰。
                double scale=p.focus*fade*std::min(.22*p.pressure,gap)*ramp(gap/.12)/norm2(w);
                for (int t=0;t<3;++t) {
                    int i=q[(j+t)%4];
                    // 受压侧变硬时同步减小额外补偿，避免增大硬度反而压得更深。
                    double ratio=std::min(1.,mobility[i]/p.centerFlex)*ramp(mobility[i]/.50);
                    attenuation[i]=std::max(attenuation[i],scale*w[t]*ratio);
                }
            }
        }
        if (!changed) return false;
        for (int i=0;i<n;++i) if (attenuation[i]>0.) {
            touch(i,affected);
            extra[i]=capped(base[i]+extra[i]-direction(i)*attenuation[i],mat[i].z)-base[i];
        }
        return true;
    }

    /** 逐面比较四角方向和两条对角线。在即将反折的地方，沿本轮新增位移二分安全比例。 */
    void protect() {
        using namespace detail;
        for(int f:activeFaces)faceSeen[f]=0;
        activeFaces.clear();
        for(int i:affected) {
            if(norm2(extra[i])==0.)continue;
            for(int k=incidentStart[i];k<incidentStart[i+1];++k) {
                int j=incident[k];
                if(faceSeen[j])continue;
                const Quad& q=faces[j];
                if(norm2(extra[q[0]])+norm2(extra[q[1]])+norm2(extra[q[2]])+norm2(extra[q[3]])>1.e-14) {
                    faceSeen[j]=1;
                    activeFaces.push_back(j);
                }
            }
        }
        for (int pass=0; pass<12; ++pass) {
            std::fill(attenuation.begin(),attenuation.end(),1.);
            bool changed = false;
            for (int f : activeFaces) {
                const Quad& q = faces[f];
                const int corners=q[2]==q[3]?3:4;
                Vec u[4],v[4],du[4],dv[4],before[4];
                for (int j=0; j<corners; ++j) {
                    int c=q[j], a=q[(j+1)%corners], b=q[(j+corners-1)%corners];
                    u[j] = pos[a]-pos[c]; v[j] = pos[b]-pos[c];
                    du[j] = extra[a]-extra[c]; dv[j] = extra[b]-extra[c];
                    before[j] = cross(u[j],v[j]);
                }
                auto safe = [&](double t) {
                    Vec after[4];
                    for (int j=0;j<corners;++j) {
                        after[j] = cross(u[j]+du[j]*t,v[j]+dv[j]*t);
                        if (dot(before[j],after[j]) < .36*norm2(before[j])) return false;
                    }
                    if(corners==3)return true;
                    for (int j=0;j<2;++j) {
                        const double old = dot(unit(before[j]),unit(before[j+2]));
                        const double now = dot(unit(after[j]),unit(after[j+2]));
                        if (old > 0 && now < std::min(.14,old*.45)) return false;
                    }
                    return true;
                };
                if (safe(1.)) continue;
                double low=0., high=1.;
                for (int step=0;step<12;++step) {
                    double t=.5*(low+high);
                    if (safe(t)) low=t;
                    else high=t;
                }
                changed = true;
                for (int i: q) attenuation[i] = std::min(attenuation[i],low);
            }
            if (!changed) break;
            // 让同一面邻点的保护渐变，防止短边把周围长边扯出新的折角。
            reduction = attenuation;
            for (int f : activeFaces) {
                const Quad& q = faces[f];
                double w = 1.;
                for (int i: q) w = std::min(w,attenuation[i]);
                if (w < 1.) for (int i: q) reduction[i] = std::min(reduction[i],.38+.62*w);
            }
            for (int i:affected) extra[i] = extra[i]*reduction[i];
        }
    }

public:
    /** 创建静息拓扑并分区。
     * Args:
     *   count、nf 为点数和四边面数。xyz[N,3]、quads[F,4]、regions[N] 和 materials[N,3]
     *   依次传入静息世界毫米、四边面点号、分区号和硬度/韧性/毫米上限。
     */
    Solver(int count, int nf, const double* xyz, const int* quads, const int* regions, const double* materials,double scale)
        : n(count), rest(n), mat(n), pos(n), normal(n), base(n), extra(n), neighbour(n), mobility(n),
          attenuation(n), degree(n), region(regions,regions+n), faces(nf), loads(n), faceBounds(nf) {
        using namespace detail;
        heightScale=scale;
        for (int i=0; i<n; ++i) {
            if (region[i]<0 || region[i]>=28) checkNoEntry();
            rest[i] = read(xyz+3*i);
            for(int side=0;!scale && side<2;++side){
                double u=rest[i].x*(1.-2.*side),y=rest[i].y,z=rest[i].z;
                if(region[i]==side+1&&u>42.&&z>1160.&&z<1372.&&y<54.&&y>-146.)sockets[side].wall.push_back(i);
                if(region[i]==6+11*side&&z>1183.&&u<199.)sockets[side].arm.push_back(i);
            }
            int g = sector(region[i]);
            samples[g].push_back(i);
            points[family(g)].ids.push_back(i);
        }
        for(auto& s:sockets){
            std::sort(s.wall.begin(),s.wall.end(),[&](int i,int j){
                int a=static_cast<int>(rest[i].z/18.),b=static_cast<int>(rest[j].z/18.);
                return a!=b?a<b:rest[i].y<rest[j].y;
            });
        }
        set_materials(materials);
        pairs.reserve(n);
        marked.resize(n);
        faceSeen.resize(nf);
        std::vector<Vec> centers(nf);
        std::vector<unsigned> normalSources(n);
        for (int f=0; f<nf; ++f) {
            int group=0, best=0;
            std::array<int,14> votes{};
            for (int k=0; k<4; ++k) {
                int i = quads[4*f+k];
                if (i<0 || i>=n) checkNoEntry();
                faces[f][k] = i;
                // Triangles use a repeated final index only in the four-slot BVH storage.
                if(k==3 && i==faces[f][2])continue;
                degree[i] += 2.;
                centers[f] += rest[i]*(quads[4*f+2]==quads[4*f+3]?1./3.:.25);
                ++votes[sector(region[i])];
            }
            for (int g=0;g<14;++g) if (votes[g] > best) { best = votes[g]; group=g; }
            surfaces[group].ids.push_back(f);
            unsigned mask=0;
            for(int i:faces[f])mask|=1u<<sector(region[i]);
            targetMask[group]|=mask;
            for(int i:faces[f])normalSources[i]|=mask;
        }
        for(int g=0;g<14;++g)
            for(int f:surfaces[g].ids)
                for(int i:faces[f])normalMask[g]|=normalSources[i];
        for (Tree& tree: surfaces) {
            tree.build(0,static_cast<int>(tree.ids.size()),centers);
            tree.prepare_cells(faces,rest);
        }
        // 每个角色只编一次方向表，不维护逐面黑名单。需要法线回投的方向还依赖邻区的点。
        for(int a=0;a<14;++a)for(int b=0;b<14;++b)if(allowed(a,b) && !samples[a].empty() && !surfaces[b].ids.empty()) {
            int x=std::min(a,b),y=std::max(a,b);
            bool thigh=x==1 && kind(y)==5;
            double spacing=30.;
            if(x==0)spacing=85.;
            if(x==1 && kind(y)==2)spacing=120.;
            if(thigh)spacing=177.;
            if(family(a)==family(b))spacing=115.;
            if(x>1 && kind(a)>=5 && kind(b)>=5)spacing=9.;
            const bool projected=((kind(b)==2 || kind(b)==3)&&(kind(a)==4 || kind(a)==1))
                    || ((kind(a)==2 || kind(a)==3)&&kind(b)==1);
            unsigned needs=(1u<<a)|(projected?normalMask[b]:targetMask[b]);
            double radius=reach[kind(b)];
            if(scale){spacing*=scale;thigh=false;}
            links.push_back({a,b,needs,radius*radius,(spacing-.001)*(spacing-.001),thigh});
        }
        normalState=std::make_unique<std::atomic<int>[]>(n);
        incidentStart.resize(n+1);
        for(int i=0;i<n;++i) {
            incidentStart[i+1]=incidentStart[i]+int(degree[i]/2.);
            normalState[i].store(0,std::memory_order_relaxed);
        }
        incident.resize(incidentStart.back());
        auto where=incidentStart;
        for(int j=0;j<nf;++j)for(int k=0;k<(faces[j][2]==faces[j][3]?3:4);++k){
            int i=faces[j][k];
            incident[where[i]++]=j;
        }
        for (Tree& tree: points) {
            tree.leaf = 24;
            tree.build(0,static_cast<int>(tree.ids.size()),rest);
        }
    }

    /** 更换材料。values[N,3] 是硬度、韧性、上限，保留现有静息拓扑和查询树。 */
    void set_materials(const double* values) {
        for (int i=0; i<n; ++i) {
            Vec m = detail::read(values+3*i);
            if (!(m.x>=0 && m.x<=1 && m.y>=0 && m.y<=1 && m.z>=0 && m.z<=50))
                checkNoEntry();
        }
        for (int i=0; i<n; ++i) {
            mat[i] = detail::read(values+3*i);
            mobility[i] = detail::compliance(mat[i]);
        }
    }

    /** 仅准备未变形蒙皮基线（推进 cycle、更新 pos、包围盒与 14 扇区 BVH 粗盒），供防穿模限位安全查询，不产生回环反馈。 */
    void prepare_baseline(const double* xyz) {
        using namespace detail;
        if(++cycle==std::numeric_limits<int>::max()) {
            for(int i=0;i<n;++i)normalState[i].store(0,std::memory_order_relaxed);
            cycle=1;
        }
        unsigned moved=firstSolve?0x3fffu:0u;
        firstSolve=false;
        for (int i=0;i<n;++i) {
            Vec current=read(xyz+3*i);
            if(pos[i].x!=current.x || pos[i].y!=current.y || pos[i].z!=current.z) {
                moved|=1u<<sector(region[i]);
                pos[i]=current;
            }
        }
        for(int a=0;a<14;++a) {
            if(moved&(1u<<a)) {
                bounds[a]={};
                for(int i:samples[a])bounds[a].add(pos[i]);
            }
            if(moved&targetMask[a])surfaces[a].refit_cells(pos);
        }
        pendingMoved|=moved;
        baselineReady=true;
    }

    /** 估算薄肢段局部厚度 T（mm），用于薄前臂/手腕等部位防穿背限位 Lthin <= 0.35 * T。 */
    double estimate_limb_thickness_mm(int sec, Vec p, Vec outward) {
        using namespace detail;
        const int k = kind(sec);
        // Torso & head are thick volumes; thin-limb thickness guard applies to arms/legs/hands/feet
        if (k <= 1 || sec < 0 || sec >= 14 || surfaces[sec].ids.empty()) return 50.0;
        // Probe along -outward inside the same limb sector to find the opposing back surface
        const double maxSpan = (k == 4 || k == 7) ? 45.0 : (k == 3) ? 85.0 : 140.0;
        const Vec probe = p - outward * maxSpan;
        Hit backHit{maxSpan * maxSpan};
        nearest(surfaces[sec], 0, probe, backHit);
        if (backHit.tri >= 0) {
            const Quad& q = faces[backHit.tri/2];
            const int tk = backHit.tri%2;
            const Vec w = backHit.bary;
            const Vec nb = unit(direction(q[0])*w.x + direction(q[tk+1])*w.y + direction(q[tk+2])*w.z);
            if (dot(nb, outward) < -0.25) {
                const double T = std::abs(dot(p - backHit.point, outward));
                if (T > 4.0) return std::clamp(0.35 * T, 2.0, 50.0);
            }
        }
        // Fallback conservative limb thickness limit if opposing face was outside search
        return (k == 4) ? 8.0 : (k == 3) ? 14.0 : (k == 2) ? 20.0 : 28.0;
    }

    /** 在未变形 14 扇区 BVH 上执行外部刚体（球/胶囊/圆角盒）精确三角面最小 SDF 查询。 */
    bool query_external_shape(const FSoftContactColliderDesc& descCS, double maxMM, double safeRatio, double floorMM,
        TArray<FSoftSurfaceHit>& outHits, FSoftSurfaceHit& outDeepest, FSoftSurfaceHit& outBinding) {
        using namespace detail;
        outHits.Reset();
        outDeepest = FSoftSurfaceHit{};
        outBinding = FSoftSurfaceHit{};
        if (!baselineReady) return false;
        SoftShapeQuery::FShapeMM shape;
        if (!SoftShapeQuery::FShapeMM::FromDescCS(descCS, shape)) return false;

        const double pad = shape.BoundingRadius + 3.0;
        Box qBox;
        qBox.lo = {shape.Center.X - pad, shape.Center.Y - pad, shape.Center.Z - pad};
        qBox.hi = {shape.Center.X + pad, shape.Center.Y + pad, shape.Center.Z + pad};

        double bestDepth = -1e18;
        double bestExcess = -1e18;

        auto inspectTri = [&](int sec, int faceId, int triSlot, int v0, int v1, int v2) {
            const FVector3d A(pos[v0].x, pos[v0].y, pos[v0].z);
            const FVector3d B(pos[v1].x, pos[v1].y, pos[v1].z);
            const FVector3d C(pos[v2].x, pos[v2].y, pos[v2].z);
            FVector3d pt, bary, grad;
            const double phi = SoftShapeQuery::MinPhiOnTriangle(shape, A, B, C, pt, bary, grad);
            if (phi >= 0.5) return; // outside contact band

            const Vec n0 = direction(v0), n1 = direction(v1), n2 = direction(v2);
            const Vec outN = unit(n0 * bary.X + n1 * bary.Y + n2 * bary.Z);
            const FVector3d outN3(outN.x, outN.y, outN.z);
            const double depth = -phi;
            // Interpolate material capacity (strict conservative minimum across triangle vertices)
            const auto matCap = [&](int v) -> double {
                if (mobility[v] <= 0.0) return 0.0;
                return (floorMM > 0.0 && mat[v].x < 0.72) ? std::max(mat[v].z, floorMM) : mat[v].z;
            };
            const double localCap = std::min({matCap(v0), matCap(v1), matCap(v2)});
            const double lThin = estimate_limb_thickness_mm(sec, {pt.X, pt.Y, pt.Z}, outN);
            const double allow = std::min({safeRatio * localCap, maxMM, lThin});
            const double excess = depth - allow;

            // Separation direction pushes the collider OUT along -grad (usually aligned with skin outward normal)
            FVector3d sepDir = (-grad).GetSafeNormal();
            if ((sepDir | outN3) < -0.15) sepDir = outN3;

            FSoftSurfaceHit hit;
            hit.ProbeId = INDEX_NONE;
            hit.Sector = sec;
            hit.TriId = 2 * faceId + triSlot;
            hit.Bary = bary;
            hit.PointMM = pt;
            hit.Outward = outN3;
            hit.SeparationDir = sepDir;
            hit.SignedDepthMM = std::max(0.0, depth);
            hit.LocalMM = localCap;
            hit.AllowMM = allow;
            hit.ExcessMM = excess;

            if (depth > 0.0 || excess > -0.5) {
                outHits.Add(hit);
            }
            if (depth > bestDepth) { bestDepth = depth; outDeepest = hit; }
            if (excess > bestExcess) { bestExcess = excess; outBinding = hit; }
        };

        auto traverse = [&](auto&& self, Tree& tree, int sec, int nodeIdx) -> void {
            const auto& node = tree.nodes[nodeIdx];
            if (!node.box.touches(qBox)) return;
            if (node.cell >= 0 && tree.state[node.cell].load(std::memory_order_acquire) != 2)
                refine(tree, node.cell);
            if (node.right < 0) {
                for (int j = node.first; j < node.stop; ++j) {
                    const int f = tree.ids[j];
                    if (!faceBounds[f].touches(qBox)) continue;
                    const Quad& q = faces[f];
                    inspectTri(sec, f, 0, q[0], q[1], q[2]);
                    if (q[2] != q[3]) inspectTri(sec, f, 1, q[0], q[2], q[3]);
                }
                return;
            }
            self(self, tree, sec, nodeIdx + 1);
            self(self, tree, sec, node.right);
        };

        for (int sec = 0; sec < 14; ++sec) {
            if (surfaces[sec].ids.empty() || !surfaces[sec].nodes[0].box.touches(qBox)) continue;
            traverse(traverse, surfaces[sec], sec, 0);
        }
        return !outHits.IsEmpty();
    }

    /** 在未变形 14 扇区 BVH 上查询单个手部/前臂探针与所有合法目标扇区的最近接触与超限额。 */
    bool query_probe_targets(int probeSolverId, const FVector3d& probePosMM, int probeSector, const FVector3d& probeRestMM,
        double selfMaxMM, double safeRatio, FSoftSurfaceHit& outWorst) {
        using namespace detail;
        outWorst = FSoftSurfaceHit{};
        if (!baselineReady || probeSector < 0 || probeSector >= 14) return false;
        const Vec p{probePosMM.X, probePosMM.Y, probePosMM.Z};
        const Vec pRest{probeRestMM.X, probeRestMM.Y, probeRestMM.Z};
        bool found = false;
        double worstExcess = -1e18;

        for (int b = 0; b < 14; ++b) {
            if (!allowed(probeSector, b) || surfaces[b].ids.empty()) continue;
            const double searchR = std::max(reach[kind(b)], selfMaxMM + 16.0);
            const double searchR2 = searchR * searchR;
            if (surfaces[b].nodes[0].box.distance2(p) > searchR2) continue;

            Hit hit{searchR2};
            nearest(surfaces[b], 0, p, hit);
            if (hit.tri < 0) continue;

            // Evaluate raw hit, and on slender arms also check 2-step smooth-normal projection (keep stricter constraint)
            auto evalHit = [&](const Hit& h) -> bool {
                const Quad& q = faces[h.tri/2];
                const int tk = h.tri%2;
                const int x = q[0], y = q[tk+1], z = q[tk+2];
                const Vec t = h.bary;
                const Vec nt = unit(direction(x)*t.x + direction(y)*t.y + direction(z)*t.z);
                const double signedDepth = dot(h.point - p, nt);
                if (signedDepth <= -2.0) return false;
                const Vec bind = rest[x]*t.x + rest[y]*t.y + rest[z]*t.z;
                const double safe = guard(probeSector, b, pRest, bind, heightScale);
                if (safe <= 0.02) return false; // Anatomical fold root excluded cleanly

                const double targetCap = mat[x].z * t.x + mat[y].z * t.y + mat[z].z * t.z;
                const double localCap = safe * targetCap;
                const double lThin = estimate_limb_thickness_mm(b, h.point, nt);
                const double allow = std::min({safeRatio * localCap, selfMaxMM, lThin});
                const double excess = signedDepth - allow;
                if (excess > worstExcess) {
                    worstExcess = excess;
                    outWorst.ProbeId = probeSolverId;
                    outWorst.Sector = b;
                    outWorst.TriId = h.tri;
                    outWorst.Bary = FVector3d(t.x, t.y, t.z);
                    outWorst.PointMM = FVector3d(h.point.x, h.point.y, h.point.z);
                    outWorst.Outward = FVector3d(nt.x, nt.y, nt.z);
                    outWorst.SeparationDir = FVector3d(nt.x, nt.y, nt.z);
                    outWorst.SignedDepthMM = std::max(0.0, signedDepth);
                    outWorst.LocalMM = localCap;
                    outWorst.AllowMM = allow;
                    outWorst.ExcessMM = excess;
                    found = true;
                }
                return true;
            };

            evalHit(hit);
            if (kind(b) == 2 || kind(b) == 3) {
                Hit smooth = hit;
                for (int step = 0; step < 2; ++step) {
                    const Quad& q = faces[smooth.tri/2];
                    const int tk = smooth.tri%2;
                    const Vec w = smooth.bary;
                    const Vec axis = unit(direction(q[0])*w.x + direction(q[tk+1])*w.y + direction(q[tk+2])*w.z);
                    const double dist = dot(smooth.point - p, axis);
                    if (dist <= 0.1) break;
                    Vec proj = p + axis * dist;
                    proj += (proj - smooth.point) * 0.45;
                    const double off = norm2(proj - smooth.point);
                    if (off < 1e-6) break;
                    Hit next{off + 1e-10};
                    nearest(surfaces[b], 0, proj, next);
                    if (next.tri < 0) break;
                    smooth = next;
                    smooth.d2 = norm2(p - smooth.point);
                }
                if (smooth.tri != hit.tri) evalHit(smooth);
            }
        }
        return found;
    }

    /** 严格模式变形后表面微间隙门禁（0.1 mm 正间隙分离 + protect 防翻面复查，最多 2 轮）。 */
    double strict_surface_gate(const TArray<FSoftContactColliderDesc>& objects, double floorMM) {
        using namespace detail;
        double maxResidual = 0.0;
        if (objects.IsEmpty()) return 0.0;
        constexpr double ClearanceMM = 0.10;
        for (int pass = 0; pass < 2; ++pass) {
            bool adjusted = false;
            maxResidual = 0.0;
            for (const auto& obj : objects) {
                if (obj.Strength <= 0.f) continue;
                SoftShapeQuery::FShapeMM shape;
                if (!SoftShapeQuery::FShapeMM::FromDescCS(obj, shape)) continue;
                const double pad = shape.BoundingRadius + 12.0;
                const Vec c{shape.Center.X, shape.Center.Y, shape.Center.Z};
                for (int i : affected) {
                    if (mobility[i] <= 0.0) continue;
                    const Vec cur = pos[i] + extra[i];
                    if (norm2(cur - c) > pad * pad) continue;
                    FVector3d grad;
                    const double phi = shape.EvalPhiAndGrad(FVector3d(cur.x, cur.y, cur.z), grad);
                    const double pen = -(phi - ClearanceMM);
                    if (pen > 0.0) {
                        const Vec g{grad.X, grad.Y, grad.Z};
                        const Vec nOut = direction(i);
                        if (-dot(g, nOut) <= 0.05) continue;
                        const double cap = (floorMM > 0.0 && mat[i].x < 0.72) ? std::max(mat[i].z, floorMM) : mat[i].z;
                        const Vec nextExtra = capped(base[i] + extra[i] + g * pen, cap) - base[i];
                        const Vec finalP = pos[i] + nextExtra;
                        FVector3d g2;
                        const double rem = std::max(0.0, -shape.EvalPhiAndGrad(FVector3d(finalP.x, finalP.y, finalP.z), g2));
                        maxResidual = std::max(maxResidual, rem);
                        if (norm2(nextExtra - extra[i]) > 1e-8) {
                            extra[i] = nextExtra;
                            adjusted = true;
                        }
                    }
                }
            }
            if (!adjusted) break;
            protect();
        }
        return maxResidual;
    }

    /** 在已准备好的未变形基线上求解全身与外部物体接触。 */
    int solve_prepared(const double* previous, double* total,
        const TArray<FSoftContactColliderDesc>& objects, double floorMM, int& hits, bool bStrictSurface, double* outResidualMM) {
        using namespace detail;
        unsigned moved = pendingMoved;
        pendingMoved = 0u;
        if(previous) {
            for(int i=0;i<n;++i) {
                base[i]=capped(read(previous+3*i)*ramp((1.-mat[i].x)/.15),mat[i].z);
                pos[i]+=base[i];
            }
            moved=0x3fffu;
            for(int a=0;a<14;++a) {
                bounds[a]={};
                for(int i:samples[a])bounds[a].add(pos[i]);
                surfaces[a].refit_cells(pos);
            }
        } else if(hadPrior) std::fill(base.begin(),base.end(),Vec{});
        hadPrior=previous!=nullptr;
        for(int i:affected) {
            marked[i]=0;
            extra[i]={};
            loads[i]={};
        }
        affected.clear();
        int contacts = 0;
        pairs.clear();
        batches.clear();
        depthByPair.fill(0.);
        for(const auto& link:links) {
            if(!(moved&link.needs))continue;
            int a=link.a,b=link.b;
            auto& list=queries[14*a+b];
            list.clear();
            const auto& target=surfaces[b];
            const auto& bound=target.nodes[0].box;
            if(!bounds[a].touches(bound))continue;
            for(int i:samples[a]) {
                Vec p=pos[i];
                if(p.x<bound.lo.x || p.x>bound.hi.x || p.y<bound.lo.y || p.y>bound.hi.y ||
                   p.z<bound.lo.z || p.z>bound.hi.z)continue;
                if(!possible(target,0,i,link))continue;
                list.push_back({i,a,b,Hit{link.radius2}});
            }
            for(size_t start=0;start<list.size();start+=64)
                batches.push_back({list.data()+start,list.data()+std::min(start+64,list.size())});
        }
        // 交错分给各片，避免正在按压的指尖样本集中在同一批。每项只写自己的投影结果。
        dispatch(batches.size()>=15, [&](int lane,int lanes){
            for(size_t j=lane;j<batches.size();j+=lanes) {
                for(auto item=batches[j].begin;item!=batches[j].end;++item){
                    auto& query=*item;
                    const int i=query.i,a=query.source,b=query.target;
                    auto& target=surfaces[b];
                    Hit& hit=query.hit;
                    nearest(target,0,pos[i],hit);
                    // 手臂受压时，几何最近面会突然换边。沿插值法线回投，求同一处的平滑接触点。
                    const bool srcArm = kind(a)==2 || kind(a)==3;
                    const bool dstArm = kind(b)==2 || kind(b)==3;
                    if (hit.tri >= 0 && ((dstArm && (kind(a)==4 || kind(a)==1)) || (srcArm && kind(b)==1))) {
                        for (int step=0;step<7;++step) {
                            const Quad& q = faces[hit.tri/2];
                            int k = hit.tri%2;
                            const Vec w = hit.bary;
                            Vec axis = unit(direction(q[0])*w.x+direction(q[k+1])*w.y+direction(q[k+2])*w.z);
                            double distance = dot(hit.point-pos[i],axis);
                            if (distance <= .1) break;
                            Vec projected = pos[i]+axis*distance;
                            projected += (projected-hit.point)*(kind(a)==4 ? .48 : .10);
                            double offset = norm2(projected-hit.point);
                            if (offset<1.e-6) break;
                            Hit next{offset+1.e-10};
                            nearest(target,0,projected,next);
                            if (next.tri<0) break;
                            hit = next;
                            hit.d2 = norm2(pos[i]-hit.point);
                        }
                    }
                }
            }
        });
        for(const auto& list:queries)
            for(const auto& q:list)
                if(q.hit.tri>=0)contacts+=press(q.i,q.source,q.target,q.hit);
        // Pressure-weighted bind-space cells retain the peak without snapping the kernel.
        if(heightScale && pairs.size()>600){
            std::vector<double> mass(pairs.size());
            TMap<FIntVector4,int> kernels;
            kernels.Reserve(int(pairs.size()));
            int kept=0;
            for(size_t j=0;j<pairs.size();++j){
                const auto& c=pairs[j];
                if(c.group!=-1 || c.probe>=0){
                    pairs[kept++]=c;
                    continue;
                }
                const auto& point=c.data.bind;
                const double step=2.5;
                FIntVector4 key(FMath::FloorToInt(point.x/step),FMath::FloorToInt(point.y/step),
                                FMath::FloorToInt(point.z/step),c.data.region);
                const int index=kernels.FindOrAdd(key,kept);
                double w=std::max(1.e-9,c.data.pressure);
                if(index==kept){mass[index]=w;pairs[kept++]=c;}
                else {
                    auto& d=pairs[index].data;
                    double t=w/(mass[index]+=w);
                    d.center=d.center*(1.-t)+c.data.center*t;
                    d.bind=d.bind*(1.-t)+c.data.bind*t;
                    d.axis=d.axis*(1.-t)+c.data.axis*t;
                    d.pressure=std::max(d.pressure,c.data.pressure);
                }
            }
            for(const auto& cell:kernels){
                auto& d=pairs[cell.Value].data;
                d.axis=unit(d.axis);
            }
            pairs.resize(kept);
        }
        supports.clear();
        auto axis=[](FVector v){return Vec{-v.Y,-v.X,v.Z};};
        for(const auto& obj:objects) {
            if(obj.Strength<=0)continue;
            Vec center=axis(obj.Center)*10., x=unit(axis(obj.AxisX)), y=unit(axis(obj.AxisY)), z=unit(axis(obj.AxisZ));
            double radius=obj.Radius*10., bevel=obj.BevelRadius*10.;
            int start=int(pairs.size());
            Vec mean;
            double weight=0.,moment=0.;
            for(int i=0;i<n;++i) {
                if(mobility[i]<=0.)continue;
                Vec v=pos[i]-center;
                double dist;
                if(obj.Shape==ESoftContactShape::RoundedBox){
                    Vec u{dot(v,x),dot(v,y),dot(v,z)};
                    Vec q{std::abs(u.x)-10.*obj.HalfExtents.X+bevel,std::abs(u.y)-10.*obj.HalfExtents.Y+bevel,std::abs(u.z)-10.*obj.HalfExtents.Z+bevel};
                    Vec out{std::max(0.,q.x),std::max(0.,q.y),std::max(0.,q.z)};
                    double top=std::max({q.x,q.y,q.z});
                    dist=std::sqrt(norm2(out))+std::min(0.,top)-bevel;
                    if(dist>=0.)continue;
                    auto blend=[top](double a,double b){return std::copysign(std::max(0.,a-std::min(0.,top)+1.),b);};
                    v=x*blend(q.x,u.x)+y*blend(q.y,u.y)+z*blend(q.z,u.z);
                }else{
                    if(obj.Shape==ESoftContactShape::Capsule){
                        double span=std::max(0.,obj.HalfExtents.Z*10.-radius);
                        v=v-z*std::clamp(dot(v,z),-span,span);
                    }
                    dist=std::sqrt(norm2(v))-radius;
                }
                if(dist>=0.)continue;
                Vec push=unit(v),outward=direction(i);
                double facing=-dot(push,outward);
                if(facing<=.08)continue;
                double limit=mat[i].x<.72?std::max(mat[i].z,floorMM):mat[i].z;
                double depth=std::min(limit,-dist*obj.Strength)*ramp((facing-.08)/.45);
                if(depth<=0.)continue;
                int g=sector(region[i]);
                pairs.push_back({family(g),-1,{pos[i],rest[i],unit(outward*.8-push*.2),region[i],depth,1./width[kind(g)],mobility[i]}});
                pairs.back().data.external=true;
                supports.push_back({i,push,depth,limit});
                weight+=depth;
                Vec delta=pos[i]-mean;
                mean+=delta*(depth/weight);
                moment+=depth*dot(delta,pos[i]-mean);
            }
            for(int k=start;k<int(pairs.size());++k)pairs[k].data.focus=1.-ramp((moment/weight-49.)/176.);
        }
        hits=int(supports.size());
        if (contacts || hits) {
            for (double& p: depthByPair) {
                p = 1./(1.+p*p*p*p);
            }
            // 同一施压部位的双向命中合为一片，按压量加权在线计算均方半径。
            // 这样大面积贴合沿用原分布，小面积点按会随入深扩宽。
            struct Footprint { Vec mean; double weight=0., moment=0.; };
            std::array<Footprint,14> zones{};
            for (const Contact& c : pairs) if (c.probe >= 0) {
                auto& z = zones[c.probe];
                const double w = c.data.pressure*c.localWeight;
                z.weight += w;
                Vec d = c.data.center-z.mean;
                z.mean += d*(w/z.weight);
                z.moment += w*dot(d,c.data.center-z.mean);
            }
            for (Contact& c: pairs) {
                if (c.probe >= 0) {
                    const auto& z = zones[c.probe];
                    // 半径在 7 至 15 mm 间由局部响应过渡到面接触。
                    double focus = c.localWeight*(1.-ramp((z.moment/z.weight-49.)/176.));
                    if (focus>0.) {
                        c.data.focus = focus;
                        c.data.invWidth = 1./((1.-focus)/c.data.invWidth+focus*c.compactWidth);
                        c.data.pressure += focus*(c.compactPressure-c.data.pressure);
                    }
                }
                if (c.group >= 0) c.data.pressure *= depthByPair[c.group];
            }
            // 只有确实产生压力时才准备受力点树，大多数普通摆动可以省掉这一步。
            std::array<bool,5> needsPoints{};
            for(const auto& pair:pairs)needsPoints[pair.part]=true;
            for(int g=0;g<5;++g)if(needsPoints[g])points[g].refit(pos,nullptr);
            // 各线程只登记自己实际访问的点，不清空整张网格。
            dispatch(pairs.size()>=120, [&](int lane,int lanes){
                for(const auto& c:pairs)spread(points[c.part],0,c.data,lane,lanes);
            });
            for(auto& list:lanePoints) {
                affected.insert(affected.end(),list.begin(),list.end());
                list.clear();
            }
            for (int i:affected) {
                const auto& load = loads[i];
                Vec d = load.weight > 0. ? load.dir*(load.peak/load.weight) : Vec{};
                if (load.rim>0.) d += normal[i]*(load.rim*ramp((1.68-load.peak/load.rim)/1.38));
                extra[i] = capped(base[i]+d,mat[i].z) - base[i];
            }
            // 手臂上的受压斑顺横环和纵线过渡，避免一根手指在稀疏的外侧边环留下尖脊。
            for(int i:affected) {
                int type=kind(sector(region[i]));
                if((type!=2 && type!=3) || mobility[i]<=0. || norm2(extra[i])==0.)continue;
                Vec sum;
                for(int k=incidentStart[i];k<incidentStart[i+1];++k) {
                    const Quad& q=faces[incident[k]];
                    if(q[2]==q[3]){
                        for(int j=0;j<3;++j)if(q[j]!=i)sum+=extra[q[j]];
                    }else sum+=(q[0]==i || q[2]==i)?extra[q[1]]+extra[q[3]]:extra[q[0]]+extra[q[2]];
                }
                neighbour[i]=sum;
            }
            for (int i:affected) {
                int type = kind(sector(region[i]));
                if ((type==2 || type==3) && mobility[i]>0. && norm2(extra[i])>0.) {
                    const auto& load = loads[i];
                    double mix = .09+.33*ramp(2.-load.peak/std::max(.1,load.rim));
                    // 受压斑刚扫到的边缘也要渐进，不能在第一步就混入完整的邻点位移。
                    mix *= ramp((load.peak+load.rim)/.3);
                    Vec smoothed = extra[i]*(1.-mix) + neighbour[i]*(mix/degree[i]);
                    extra[i] = capped(base[i]+smoothed,mat[i].z) - base[i];
                }
            }
            protect();
            // 第一次保护可能减小施压侧的位移，复查余深后仍需保留四边面方向。
            if (std::any_of(pairs.begin(),pairs.end(),[](const Contact& c) {
                return c.source>=0 && c.data.focus>0.;
            }) && support()) protect();
        }
        const int nearPairs=heightScale?0:bothSockets();
        if(nearPairs) {
            for(auto& s:sockets) {
                for(int i:s.arm)if(norm2(extra[i])>0.)touch(i,affected);
                for(int i:s.wall)if(norm2(extra[i])>0.)touch(i,affected);
            }
            protect();
        }
        contacts+=nearPairs;
        for(auto& s:supports){
            touch(s.i,affected);
            extra[s.i]=capped(extra[s.i]+s.axis*std::max(0.,s.depth-dot(extra[s.i],s.axis)),s.limit);
        }
        if(hits){
            for(int i:affected)if(loads[i].external){
                Vec sum;
                int count=0;
                for(int k=incidentStart[i];k<incidentStart[i+1];++k){
                    auto& q=faces[incident[k]];
                    int arity=q[2]==q[3]?3:4;
                    for(int j=0;j<arity;++j)if(q[j]==i){
                        sum+=extra[q[(j+1)%arity]]+extra[q[(j+arity-1)%arity]];
                        count+=2;
                    }
                }
                neighbour[i]=count?extra[i]*.81+sum*(.19/count):extra[i];
            }
            for(int i:affected)if(loads[i].external)extra[i]=neighbour[i];
            for(auto& s:supports)
                extra[s.i]=capped(extra[s.i]+s.axis*std::max(0.,s.depth-dot(extra[s.i],s.axis)),s.limit);
            protect();
        }
        if(heightScale && !affected.empty()){
            for(double step:{.42,-.18}){
                for(int i:affected){
                    Vec sum;
                    double weight=0;
                    Vec n0=direction(i);
                    for(int k=incidentStart[i];k<incidentStart[i+1];++k){
                        const auto& q=faces[incident[k]];
                        int count=q[2]==q[3]?3:4;
                        for(int j=0;j<count;++j)if(q[j]==i){
                            for(int offset:{1,count-1}){
                                int v=q[(j+offset)%count];
                                double a=std::max(0.,dot(n0,direction(v)));
                                double w=a*a/(1.+norm2(extra[i]-extra[v])*.04);
                                sum+=extra[v]*w;
                                weight+=w;
                            }
                        }
                    }
                    neighbour[i]=weight>0 && mobility[i]>0?
                        capped(base[i]+extra[i]*(1.-step)+sum*(step/weight),mat[i].z)-base[i]:extra[i];
                }
                for(int i:affected)extra[i]=neighbour[i];
            }
            protect();
        }
        double strictResidual = 0.0;
        if (bStrictSurface && hits > 0) {
            strictResidual = strict_surface_gate(objects, floorMM);
        }
        if (outResidualMM) *outResidualMM = strictResidual;
        // 专用胸腿位移存在时保留它的全部数值。其它帧只回写本次受力范围。
        if(previous) {
            for(int i=0;i<n;++i) {
                Vec d=contacts?capped(base[i]+extra[i],mat[i].z):base[i];
                total[3*i]=d.x;
                total[3*i+1]=d.y;
                total[3*i+2]=d.z;
            }
        } else {
            std::fill(total,total+3*n,0.);
            for(int i:affected) {
                Vec d=extra[i];
                total[3*i]=d.x;
                total[3*i+1]=d.y;
                total[3*i+2]=d.z;
            }
        }
        return contacts;
    }

    int solve(const double* xyz, const double* previous, double* total,
        const TArray<FSoftContactColliderDesc>& objects, double floorMM, int& hits, bool bStrictSurface = false, double* outResidualMM = nullptr) {
        prepare_baseline(xyz);
        return solve_prepared(previous, total, objects, floorMM, hits, bStrictSurface, outResidualMM);
    }
};
} // namespace SoftMesh

class FSoftContactMeshSolver
{
    TUniquePtr<SoftMesh::Solver> Core;
    TArray<double> XYZ, Output;
    TArray<FSoftContactColliderDesc> PreviousObjects;
    int PreviousContacts=-1,PreviousHits=0;
    double PreviousFloor=0;
    bool PreviousStrict=false;
    double PreviousResidual=0.0;
    static bool SameCollider(const FSoftContactColliderDesc& A,const FSoftContactColliderDesc& B){
        return A.Shape==B.Shape && A.Center==B.Center && A.AxisX==B.AxisX && A.AxisY==B.AxisY &&
            A.AxisZ==B.AxisZ && A.HalfExtents==B.HalfExtents && A.Radius==B.Radius &&
            A.BevelRadius==B.BevelRadius && A.Strength==B.Strength && A.SoftBandCm==B.SoftBandCm &&
            A.ApproachDir==B.ApproachDir && A.ApproachConfidence==B.ApproachConfidence;
    }
    void Init(const FSoftContactLodData& L,double Scale){
        PreviousContacts=-1;
        XYZ.SetNumUninitialized(L.BindMM.Num());
        Output.SetNumUninitialized(XYZ.Num());
        Core=MakeUnique<SoftMesh::Solver>(L.Regions.Num(),L.Faces.Num()/4,L.BindMM.GetData(),L.Faces.GetData(),L.Regions.GetData(),L.MaterialsMM.GetData(),Scale);
    }
public:
    void InitHeroProfile(const FSoftContactLodData& L){Init(L,0.);}
    void InitGenericMesh(const FSoftContactLodData& L){
        FBox3f Box(ForceInit);
        for(int I:L.SolverToRepRenderVertex) Box+=L.RestPositions[I];
        Init(L,FMath::Max(.001,FMath::Max(double(Box.GetSize().Z),L.ReferenceHeightCm)/165.));
    }
    bool PrepareBaseline(const FSoftContactLodData& L, const TArray<FVector3f>& Skin) {
        if (!Core || Skin.Num() != L.NumVertices) return false;
        bool bChanged = PreviousContacts < 0;
        for (int I = 0; I < L.Regions.Num(); ++I) {
            const FVector3f P = Skin[L.SolverToRepRenderVertex[I]];
            const double Bx = -P.Y * 10., By = -P.X * 10., Bz = P.Z * 10.;
            if (XYZ[I * 3] != Bx || XYZ[I * 3 + 1] != By || XYZ[I * 3 + 2] != Bz) {
                XYZ[I * 3] = Bx; XYZ[I * 3 + 1] = By; XYZ[I * 3 + 2] = Bz;
                bChanged = true;
            }
        }
        Core->prepare_baseline(XYZ.GetData());
        if (bChanged) PreviousContacts = -1;
        return true;
    }
    bool QueryExternal(const FSoftContactColliderDesc& DescCS, double MaxMM, double SafeRatio, double FloorMM,
        TArray<FSoftSurfaceHit>& OutHits, FSoftSurfaceHit& OutDeepest, FSoftSurfaceHit& OutBinding) {
        return Core && Core->query_external_shape(DescCS, MaxMM, SafeRatio, FloorMM, OutHits, OutDeepest, OutBinding);
    }
    bool QueryProbe(int32 ProbeSolverId, const FVector3d& ProbePosMM, int32 ProbeSector, const FVector3d& ProbeRestMM,
        double SelfMaxMM, double SafeRatio, FSoftSurfaceHit& OutHit) {
        return Core && Core->query_probe_targets(ProbeSolverId, ProbePosMM, ProbeSector, ProbeRestMM, SelfMaxMM, SafeRatio, OutHit);
    }
    int Solve(const FSoftContactLodData& L,const TArray<FVector3f>& Skin,const TArray<FSoftContactColliderDesc>& Objects,
        const FSoftContactSolverSettings& Settings,TArray<FVector4f>& Deltas,int& Hits,float& Peak,
        bool bStrictSurface = false, double* OutResidualMM = nullptr){
        double Floor=Settings.bUseExternalSoftFloor?10.*Settings.MinSoftTissueDepthCm:0.;
        bool Reuse=!L.bHero && PreviousContacts>=0 && Floor==PreviousFloor && bStrictSurface==PreviousStrict && Objects.Num()==PreviousObjects.Num();
        for(int I=0;Reuse && I<Objects.Num();++I)Reuse=SameCollider(Objects[I],PreviousObjects[I]);
        for(int I=0;I<L.Regions.Num();++I){
            FVector3f P=Skin[L.SolverToRepRenderVertex[I]];
            if(Reuse && (XYZ[I*3]!=-P.Y*10. || XYZ[I*3+1]!=-P.X*10. || XYZ[I*3+2]!=P.Z*10.))Reuse=false;
            XYZ[I*3]=-P.Y*10.;XYZ[I*3+1]=-P.X*10.;XYZ[I*3+2]=P.Z*10.;
        }
        if(!Reuse){
            PreviousContacts=Core->solve(XYZ.GetData(),nullptr,Output.GetData(),Objects,Floor,Hits,bStrictSurface,&PreviousResidual);
            PreviousHits=Hits;PreviousFloor=Floor;PreviousStrict=bStrictSurface;PreviousObjects=Objects;
        }
        if (OutResidualMM) *OutResidualMM = PreviousResidual;
        Hits=PreviousHits;
        int Count=PreviousContacts;
        Deltas.SetNumZeroed(L.NumVertices);
        for(int I=0;I<L.NumVertices;++I){
            int K=L.RenderToSolverVertex[I]*3;
            if(K<0)continue;
            FVector3f V(-Output[K+1]*.1,-Output[K]*.1,Output[K+2]*.1);
            Deltas[I]=FVector4f(V,V.Size());
            Peak=FMath::Max(Peak,V.Size()*10.f);
        }
        return Count;
    }
};




// USA game-thread producers only. No renderer thread follows weather pointers.
// Two task slots reuse heap lists only after the native DP completion fence.
// Addresses, instruction witnesses, cache lifecycle and renderer limits: docs/rain.md.
#include "lambo_rain.h"
#include "lambo_wdc_track.h"
#include "lambo_render_aspect.h"
#include "lambo_mod_gameplay.h"
#include "lambo_weather.h"
#include "lambo_sky_panorama.h"
#include "lambo_log.h"
#include "lambo_vehicle.h"
#include "lambo_night.h"
#include "librecomp/addresses.hpp"
#include "rt64_extended_gbi.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace {
using namespace lambo::rain;
int32_t& word(uint8_t* rdram,uint32_t a) { return MEM_W(0,static_cast<int32_t>(a)); }
int16_t& half(uint8_t* rdram,uint32_t a) { return MEM_H(0,static_cast<int32_t>(a)); }
// Guest words are native words at consecutive addresses.
void store(uint8_t* ram,uint32_t target,const uint32_t* words,size_t count) {
    std::memcpy(&word(ram,target),words,count*4);
}
bool native(uint32_t a,uint32_t bytes) { return (a&3)==0 && a>=0x80000000u && a<=0x80800000u-bytes; }
unsigned settings(uint8_t* ram,float* aspect=nullptr) {
    if (!ram || half(ram,0x800CE6AC)!=8 || half(ram,0x800CE6B4)==4) return 0;
    unsigned s=lambo_rain_settings(ram);
    if (!(s&3) || !((s>>8)&127)) return 0;
    const float target=lambo_sky_target_aspect();
    if (aspect) *aspect=target;
    return target>0 ? s : 0;
}
int slot(uint8_t* ram) {
    uint32_t task=word(ram,0x800A2BFC);
    return task==0x800BF240u ? 0 : task==0x800BF240u+0x7A50u ? 1 : -1;
}
// Race time while rain animates. Retro streaks use it directly; doubles keep
// sub-microsecond precision for centuries of play.
double race_time=0;
// Race time wrapped at cycle_seconds: ripples, lens drops and the ripple cache key.
float seconds=0;
std::array<Flow,4> flows; // Modern streaks per view
Counters stats;
struct Buffer {
    uint32_t address=0,capacity=0;
    uint64_t generation=0; // Segment::generation of the static geometry it holds
    float seconds=NAN;     // ripple time it holds
};
// Every rain block goes through these so the counters see all of the guest heap.
constexpr uint32_t guest_base=0x80000000u; // guest address of host offset 0
uint32_t heap_alloc(uint8_t* ram,uint32_t size) {
    auto* memory=static_cast<uint8_t*>(recomp::alloc(ram,size));
    if (!memory) return 0;
    stats.heap_bytes+=size;
    stats.peak_heap_bytes=std::max(stats.peak_heap_bytes,stats.heap_bytes);
    return guest_base+uint32_t(memory-ram);
}
void heap_free(uint8_t* ram,const Buffer& buffer) {
    recomp::free(ram,ram+(buffer.address-guest_base));
    stats.heap_bytes-=buffer.capacity;
}
struct List {
    std::vector<std::array<uint32_t,2>> words;
    void cmd(uint32_t a,uint32_t b=0) { words.push_back({a,b}); }
    void ex(const GfxCommand& c) { cmd(c.values.word0,c.values.word1); }
    void extension(uint32_t op) { cmd((RT64_EXTENDED_OPCODE<<24)|op); }
    void save(bool geometry) {
        cmd(0xE7000000);
        extension(G_EX_PUSHOTHERMODE_V1); extension(G_EX_PUSHCOMBINE_V1);
        extension(G_EX_PUSHPRIMCOLOR_V1);
        if (geometry) extension(G_EX_PUSHGEOMETRYMODE_V1);
    }
    void restore(bool geometry) {
        cmd(0xE7000000);
        if (geometry) extension(G_EX_POPGEOMETRYMODE_V1);
        extension(G_EX_POPPRIMCOLOR_V1); extension(G_EX_POPCOMBINE_V1);
        extension(G_EX_POPOTHERMODE_V1);
    }
    void write(uint8_t* ram,uint32_t target) const {
        store(ram,target,reinterpret_cast<const uint32_t*>(words.data()),words.size()*2);
    }
};
struct Task {
    uint64_t frame=1;   // Segment::frame stamps record emission into this task
    unsigned records=0; // distinct records seen this frame
    // Road buffers of cleared cache entries. This slot's previous task may still
    // be drawing them, so they are freed from lambo_rain_frame, behind the fence.
    std::vector<Buffer> retired;
    std::array<Buffer,4> cameras;
    std::array<Buffer,LAMBO_VEHICLE_CAPACITY> spray;
    Buffer root;
    std::vector<std::pair<uint32_t,uint32_t>> insertions;
    List copy,wrapper,camera; // command storage reused across frames
};
std::array<Task,2> tasks;

// Host copy of one segment record's static rain geometry; docs/rain.md
// "Cache lifecycle". Valid while the epoch and the identity key are unchanged.
struct Segment {
    std::array<uint32_t,3> lists{}; // road, wall, scenery list pointers (+4/+8/+12)
    unsigned style=0;               // settings bits that shape geometry
    uint64_t generation=0;          // unique per build
    bool decoded=false;
    std::vector<RoofPlane> roof;    // what keeps camera rain away from the car
    std::vector<uint32_t> vertices; // encoded guest vertex block; empty: no puddles
    std::vector<Puddle> ripples;
    float animated=NAN;             // ripple time encoded in `vertices`
    std::array<uint64_t,2> frame{}; // Task::frame of the last emission per slot
    std::array<uint32_t,2> target{};
    std::array<Buffer,2> buffers;   // per task slot, sized to `vertices`
};
std::unordered_map<uint32_t,Segment> segments;
uint64_t generations=0;
// Generous for 200-record pools; beyond it, clear and rebuild.
constexpr size_t segment_limit=1024;
constexpr unsigned geometry_settings=0x7F03; // style and intensity, not camera drops
constexpr uint32_t max_vertices=12000;       // per-segment visual limit (puddle_mesh)
constexpr uint32_t max_road_buffers=200;     // per task slot

void invalidate() {
    // Rebuilt entries get new generations, so a surviving buffer rewrites itself.
    // Buffers are not reachable from a cleared entry: hand them to their slot.
    for (auto& entry:segments) for (int i=0;i<2;++i)
        if (entry.second.buffers[i].address) tasks[i].retired.push_back(entry.second.buffers[i]);
    segments.clear(); // keeps buckets
}
void encode(const Vertex& v,uint32_t* out) {
    auto h=[](float f) { return uint32_t(uint16_t(coordinate(f))); };
    out[0]=(h(v.p.x)<<16)|h(v.p.y); out[1]=h(v.p.z)<<16; out[2]=0; out[3]=v.rgba;
}
bool decode(uint8_t* ram,uint32_t list,std::vector<Triangle>& triangles) {
    ++stats.decodes;
    return road_mesh(ram,list,triangles);
}
void build(uint8_t* ram,Segment& segment,const std::array<uint32_t,3>& lists,unsigned s) {
    ++stats.builds;
    segment.lists=lists; segment.style=s&geometry_settings; segment.generation=++generations;
    segment.vertices.clear(); segment.ripples.clear(); segment.animated=seconds;
    static std::vector<Triangle> road,part;
    static std::vector<RoofPlane> roof;
    static PuddleMesh mesh;
    // A failed decode is cached too. Rain builds only in state 8, and the track
    // loader hook clears the cache after the lists are complete.
    bool decoded=decode(ram,lists[0],road);
    roof.clear();
    for (int i:{1,2}) if (decode(ram,lists[i],part)) roof_planes(part,roof);
    segment.decoded=decoded;
    segment.roof=roof;
    if (!decoded) return;
    puddle_mesh(road,roof,(s&3)==2,seconds,float((s>>8)&127)/100,mesh);
    if (mesh.vertices.size()>max_vertices) return;
    segment.vertices.resize(mesh.vertices.size()*4);
    for (size_t i=0;i<mesh.vertices.size();++i) encode(mesh.vertices[i],&segment.vertices[i*4]);
    segment.ripples=mesh.ripples;
}
// Current geometry for a record, rebuilt when its identity key changed.
Segment& current(uint8_t* ram,uint32_t record,unsigned s,decltype(segments)::iterator found) {
    std::array<uint32_t,3> lists{uint32_t(word(ram,record+4)),uint32_t(word(ram,record+8)),
        uint32_t(word(ram,record+12))};
    if (found==segments.end()) {
        if (segments.size()>=segment_limit) {
            LAMBO_LOG("rain", "segment cache full (%zu); rebuilding\n",segments.size());
            invalidate();
        }
        found=segments.try_emplace(record).first;
    }
    Segment& segment=found->second;
    if (!segment.generation || segment.lists!=lists || segment.style!=(s&geometry_settings))
        build(ram,segment,lists,s);
    return segment;
}

const List& header() {
    static const List list=[] {
        List l; l.save(true);
        l.cmd(0xBA000020,0x00100000); // Two cycles, no texture LUT.
        l.cmd(0xB9000020,0xC8104A50); // Native fog, alpha blend, Z compare, decal.
        l.cmd(0xFCFFFFFF,0xFFFE773B); // SHADE RGB, PRIMITIVE alpha in both cycles.
        l.cmd(0xB6000000,0xFFFFFFFF); l.cmd(0xB7000000,0x10205);
        return l;
    }();
    return list;
}
uint32_t header_commands() { return uint32_t(header().words.size()); }
const List& footer() {
    static const List list=[] { List l; l.restore(true); l.cmd(0xB8000000); return l; }();
    return list;
}
// Road buffer layout, sized to the mesh: the vertex block, then the sublist
// (header, one load per 21 faces, three commands per face, footer).
uint32_t list_offset(const Segment& segment) { return uint32_t(segment.vertices.size())*4; }
uint32_t buffer_bytes(const Segment& segment) {
    uint32_t faces=uint32_t(segment.vertices.size()/12);
    return list_offset(segment)+(header_commands()+faces*3+(faces+20)/21+uint32_t(footer().words.size()))*8;
}
uint32_t face_color(const Segment& segment,size_t face) {
    const uint32_t* v=&segment.vertices[face*12];
    return 0xFFFFFF00u|((v[3]&255)+(v[7]&255)+(v[11]&255))/3;
}
uint32_t face_command(uint32_t buffer,const Segment& segment,size_t face) {
    return buffer+list_offset(segment)+(header_commands()+uint32_t(face)*3+uint32_t(face)/21+1)*8;
}
void face_alpha(uint8_t* ram,uint32_t buffer,const Segment& segment,size_t face) {
    const uint32_t color=face_color(segment,face);
    // An identical primitive-color command still flushes RT64's draw call.
    // A no-op preserves the fixed layout used by animated ripple updates.
    const uint32_t words[]{face && face_color(segment,face-1)==color ? 0u : 0xFA000000u,color};
    store(ram,face_command(buffer,segment,face)+8,words,2);
}
// Load 63 vertices into RT64's extended slots 32..94. Native slots 0..31,
// triangle order, primitive alpha and the fog blender remain unchanged.
void face_commands(uint8_t* ram,uint32_t buffer,const Segment& segment,size_t count) {
    for (size_t k=0;k<count;++k) {
        const uint32_t at=face_command(buffer,segment,k);
        if (k%21==0) {
            const uint32_t n=uint32_t(std::min<size_t>(21,count-k))*3;
            const uint32_t load[]{0x04400000u|(n<<10)|(n*16-1),buffer+uint32_t(k)*48};
            store(ram,at-8,load,2);
        }
        const uint32_t v=32+uint32_t(k%21)*3;
        const uint32_t words[]{0xE7000000,0,0xFA000000,face_color(segment,k),
            0xBF000000,(v<<17)|((v+1)<<9)|((v+2)<<1)};
        store(ram,at,words,6);
        face_alpha(ram,buffer,segment,k);
    }
}
void animate(Segment& segment) {
    if (segment.ripples.empty() || segment.animated==seconds) return;
    Vertex quad[6];
    for (const auto& p:segment.ripples) {
        float phase=ripple_phase(p,seconds);
        for (int side=0;side<ripple_sides;++side) {
            ripple(p,side,phase,quad);
            // The quad repeats two corners: a0 b0 b1 | a0 b1 a1.
            uint32_t* out=&segment.vertices[ripple_vertex(p,side)*4];
            for (int i:{0,1,2,5}) encode(quad[i],out+i*4);
            std::copy(out,out+4,out+12); std::copy(out+8,out+12,out+16);
        }
    }
    segment.animated=seconds;
}
// Brings a task buffer up to date: static geometry once per build, then
// Modern ripple vertices and their face colors when the clock moved.
void emit(uint8_t* ram,Buffer& buffer,const Segment& segment) {
    uint32_t address=buffer.address;
    size_t faces=segment.vertices.size()/12;
    if (buffer.generation!=segment.generation) {
        ++stats.full_writes;
        store(ram,address,segment.vertices.data(),segment.vertices.size());
        header().write(ram,address+list_offset(segment));
        face_commands(ram,address,segment,faces);
        footer().write(ram,address+list_offset(segment)+(header_commands()+uint32_t(faces)*3+uint32_t((faces+20)/21))*8);
    } else if (!segment.ripples.empty() && buffer.seconds!=segment.animated) {
        // Ripple vertices and primitive-alpha commands at affected boundaries.
        ++stats.ripple_writes;
        for (const auto& p:segment.ripples) for (int side=0;side<ripple_sides;++side) {
            uint32_t first=ripple_vertex(p,side);
            store(ram,address+first*16,&segment.vertices[first*4],24);
            // Re-evaluate the following face too: it may have shared the old
            // alpha, but needs to restore its own color after this animation.
            for (size_t face:{first/3,first/3+1,first/3+2})
                if (face<faces) face_alpha(ram,address,segment,face);
        }
    }
    buffer.generation=segment.generation;
    buffer.seconds=segment.animated;
}
// Fixed-size storage (root copy, camera lists, sky): allocated once, never grown.
uint32_t allocate(uint8_t* ram,Buffer& buffer,uint32_t size) {
    if (buffer.capacity<size) {
        if (buffer.address) return 0;
        uint32_t address=heap_alloc(ram,size);
        if (!address) return 0;
        buffer.address=address; buffer.capacity=size;
    }
    return buffer.address;
}
// Gives a road buffer room for `size` bytes. A rebuilt record can need more than
// its first block; the larger block replaces it. Freeing the old block here is
// as safe as rewriting it: lambo_rain_frame for this slot has already run.
bool fit(uint8_t* ram,int index,Buffer& buffer,uint32_t size) {
    if (buffer.capacity>=size) return true;
    if (!buffer.address && stats.road_buffers[index]>=max_road_buffers) return false;
    uint32_t address=heap_alloc(ram,size);
    if (!address) return false; // the old block, if any, still serves its old mesh
    stats.road_bytes+=size;
    stats.peak_road_bytes=std::max(stats.peak_road_bytes,stats.road_bytes);
    if (buffer.address) {
        heap_free(ram,buffer);
        stats.road_bytes-=buffer.capacity;
    } else ++stats.road_buffers[index];
    buffer={address,size}; // holds nothing yet
    return true;
}
// Frees what the cache dropped. Only after this slot's previous task finished.
void release(uint8_t* ram,int index) {
    for (const Buffer& buffer:tasks[index].retired) {
        heap_free(ram,buffer);
        stats.road_bytes-=buffer.capacity; --stats.road_buffers[index];
    }
    tasks[index].retired.clear();
}
bool append(uint8_t* ram,uint32_t list) {
    int index=slot(ram);
    uint32_t cursor=word(ram,0x800A39CC),task=word(ram,0x800A2BFC);
    // Record insertion points without consuming a byte of the native arena.
    // Publication splices these calls into a separate, fenced root copy.
    if (index<0 || (cursor&7) || cursor<task+0x1C0 || cursor>task+0x79C0 ||
        tasks[index].insertions.size()>=1604) return false;
    tasks[index].insertions.emplace_back(cursor,list);
    return true;
}
// Flag 8 marks a populated car slot (docs/race-fields.md); a free slot keeps a stale channel.
uint32_t car_of(uint8_t* ram,int channel) {
    for (uint32_t i=0;i<LAMBO_VEHICLE_CAPACITY;++i) {
        const uint32_t v=LAMBO_VEHICLE_BASE+i*uint32_t(sizeof(LamboVehicleRecord));
        if ((half(ram,v)&8) && half(ram,v+offsetof(LamboVehicleRecord,channel))==channel) return v;
    }
    return 0;
}
// Is the view's car under a roof? A banner or a bridge is over in a moment, so the
// rain stops only when the road around the car is covered too.
bool shelter(uint8_t* ram,unsigned s,int player) {
    int segment=half(ram,0x800BF1CC);
    uint32_t records=word(ram,0x800BF1D0);
    if (segment<0 || segment>=200 || !native(records,200*64)) return true;
    uint32_t record=records+segment*64;
    const Segment& here=current(ram,record,s,segments.find(record));
    if (!here.decoded) return true;
    const uint32_t car=here.roof.empty() ? 0 : car_of(ram,player+1);
    if (!car) return false;
    auto number=[&](size_t offset) { return std::bit_cast<float>(word(ram,car+uint32_t(offset))); };
    const Point at{number(offsetof(LamboVehicleRecord,position)),number(offsetof(LamboVehicleRecord,position)+4),
        number(offsetof(LamboVehicleRecord,position)+8)};
    const Point along{number(offsetof(LamboVehicleRecord,facing_x)),0,number(offsetof(LamboVehicleRecord,facing_z))};
    constexpr float reach=400;      // four metres before and behind
    return covered(at,here.roof) && (covered(at+along*reach,here.roof) || covered(at-along*reach,here.roof));
}
// The motion of a view's car: speed (vehicle+0x90, the speedometer's km/h)
// and steering demand (vehicle+0xB2, about +-35 at full lock). View N follows
// the car on controller channel N+1. Without one, the rain stays at rest.
Motion car_motion(uint8_t* ram,int player) {
    const uint32_t vehicle=car_of(ram,player+1);
    if (!vehicle) return {};
    float forward=std::clamp(float(word(ram,vehicle+offsetof(LamboVehicleRecord,speed)))/3.6f,-40.0f,120.0f);
    float steer=std::clamp(float(half(ram,vehicle+offsetof(LamboVehicleRecord,steering_demand)))/35,-1.0f,1.0f);
    // A car turns harder as it gains speed, up to about 0.6 rad/s; reversing turns the other way.
    return {forward,steer*0.6f*std::clamp(forward/15,-1.0f,1.0f)};
}
// Leaving the race or changing circuit starts a new epoch. Viewport count
// does not change track geometry, so it is not part of the epoch.
void epoch(uint8_t* ram) {
    static int16_t circuit=-1;
    int16_t now=half(ram,0x800CE794);
    if (half(ram,0x800CE6AC)!=8 || now!=circuit) {
        if (!segments.empty()) invalidate();
        circuit=now;
    }
}
}

namespace lambo::rain {
const Counters& counters() { return stats; }
float animation_seconds() { return seconds; }
const Flow& view_flow(int player) { return flows[size_t(std::clamp(player,0,3))]; }
int task_slot(uint8_t* ram) { return slot(ram); }
uint32_t task_storage(uint8_t* ram,uint32_t bytes) { return heap_alloc(ram,bytes); }
bool append_list(uint8_t* ram,uint32_t list) { return append(ram,list); }
}

extern "C" void lambo_rain_invalidate(void) { invalidate(); }

extern "C" void lambo_rain_frame(uint8_t* ram) {
    lambo::render::frame_aspects.begin_frame();
    int index=slot(ram);
    if (index<0) return;
    if (segments.bucket_count()<256) segments.reserve(256);
    epoch(ram);
    // The game is rebuilding this slot's task, so its last one has finished.
    release(ram,index);
    auto& task=tasks[index];
    ++task.frame; task.records=0;
    task.insertions.clear();
    using Clock=std::chrono::steady_clock;
    static auto last=Clock::now();
    auto now=Clock::now();
    float dt=std::min(std::chrono::duration<float>(now-last).count(),0.1f); last=now;
    if (settings(ram) && half(ram,0x800CE808)==0) {
        race_time+=dt;
        int players=std::clamp(int(half(ram,LAMBO_GUEST_PLAYER_COUNT_ADDR)),1,4);
        for (int p=0;p<players;++p) advance(flows[size_t(p)],car_motion(ram,p),dt);
    }
    if (half(ram,0x800CE6AC)!=8) { race_time=0; flows={}; }
    seconds=float(std::fmod(race_time,double(cycle_seconds)));
}

extern "C" unsigned lambo_rain_active(uint8_t* ram) { return settings(ram)!=0 || (lambo_night_active(ram) && lambo_sky_target_aspect()>0); }
extern "C" unsigned lambo_rain_style(uint8_t* ram) { return settings(ram)&3; }
extern "C" unsigned lambo_weather_fog_active(uint8_t* ram) {
    const auto now=lambo::weather::now(ram);
    return now.chosen || now.state!=lambo::weather::State{};
}

extern "C" void lambo_rain_publish(uint8_t* ram,uint32_t root,uint32_t bytes) {
    int index=slot(ram);
    if (index<0) return;
    if ((root&0x1fffffffu)==(uint32_t(word(ram,0x800A2BFC))&0x1fffffffu)+0x1c0)
        lambo::night::publish(ram,index);
    auto& task=tasks[index];
    static unsigned sampled=0;
    static uint32_t logged_settings=0;
    static int until_logged=0; // the scene under a new weather is complete some frames later
    if (const uint32_t current=lambo_rain_settings(ram); current!=logged_settings) { logged_settings=current; until_logged=8; }
    if (half(ram,0x800CE6AC)==8 && (++sampled<=4 || sampled%1800==0 || (until_logged>0 && --until_logged==0)))
        LAMBO_LOG("rain", "publish slot=%d settings=%x insertions=%zu records=%u bytes=%u "
            "segments=%zu decodes=%llu builds=%llu full_writes=%llu ripple_writes=%llu "
            "road_buffers=%u/%u road_bytes=%llu peak_road_bytes=%llu heap_bytes=%llu peak_heap_bytes=%llu "
            "view1_motion=%.1fm/s,%.2frad/s\n",
            index,settings(ram),task.insertions.size(),task.records,bytes,segments.size(),
            (unsigned long long)stats.decodes,(unsigned long long)stats.builds,
            (unsigned long long)stats.full_writes,(unsigned long long)stats.ripple_writes,
            stats.road_buffers[0],stats.road_buffers[1],
            (unsigned long long)stats.road_bytes,(unsigned long long)stats.peak_road_bytes,
            (unsigned long long)stats.heap_bytes,(unsigned long long)stats.peak_heap_bytes,
            flows[0].motion.forward,flows[0].motion.yaw);
    root|=0x80000000u;
    uint32_t owner=word(ram,0x800A2BFC);
    if (task.insertions.empty() || root!=owner+0x1C0 || bytes<40 ||
        (bytes&7) || bytes>0x79C0-0x1C0 || uint32_t(word(ram,root+bytes-8))!=0xB8000000u) return;
    // Native root emission is linear. Reject a stale/out-of-order insertion
    // rather than interpreting arbitrary offsets or copying a partial frame.
    uint32_t previous=root;
    for (auto [at,list]:task.insertions) {
        if (at<previous || at>=root+bytes || (at&7)) return;
        previous=at;
    }
    constexpr uint32_t capacity=0x8000+1604*24+16;
    uint32_t buffer=allocate(ram,task.root,capacity);
    if (!buffer) return;
    List& copy=task.copy; GfxCommand c{};
    copy.words.clear(); copy.words.reserve(capacity/8+1);
    // The root wrapper enabled extended addresses solely for this call.
    gEXSetRDRAMExtended(&c,0); copy.ex(c);
    size_t insertion=0;
    for (uint32_t at=root;at<root+bytes;at+=8) {
        while (insertion<task.insertions.size() && task.insertions[insertion].first==at) {
            gEXSetRDRAMExtended(&c,1); copy.ex(c);
            copy.cmd(0x06000000,task.insertions[insertion++].second);
            gEXSetRDRAMExtended(&c,0); copy.ex(c);
        }
        copy.cmd(word(ram,at),word(ram,at+4));
    }
    if (copy.words.size()*8>capacity) return;
    copy.write(ram,buffer);
    List& wrapper=task.wrapper;
    wrapper.words.clear();
    gEXEnable(&c); wrapper.ex(c);
    gEXSetRDRAMExtended(&c,1); wrapper.ex(c);
    wrapper.cmd(0x06000000,buffer);
    gEXSetRDRAMExtended(&c,0); wrapper.ex(c);
    wrapper.cmd(0xB8000000);
    wrapper.write(ram,root);
    task.insertions.clear();
}

extern "C" void lambo_rain_spray(uint8_t* ram,unsigned body) {
    unsigned s=settings(ram);
    if (!s || body>=LAMBO_VEHICLE_CAPACITY) return;
    int index=slot(ram);
    uint32_t vehicle=LAMBO_VEHICLE_BASE+body*sizeof(LamboVehicleRecord);
    float kmh=float(word(ram,vehicle+offsetof(LamboVehicleRecord,speed)));
    if (index<0 || !(half(ram,vehicle)&8) || kmh<=25) return;

    // Each wheel emits six overlapping, soft-edged puffs. Incline their faces
    // along the wake so the plume has volume from behind and in side views.
    constexpr unsigned puffs=12, vertices=puffs*5, list_at=vertices*16;
    constexpr unsigned capacity=list_at+(24+puffs*2)*8;
    auto& task=tasks[index];
    Buffer& block=task.spray[body];
    uint32_t address=allocate(ram,block,capacity);
    if (!address) return;
    if (block.generation!=task.frame) {
        float speed=std::min((kmh-25)/175,1.0f);
        float intensity=float((s>>8)&127)/100;
        List& list=task.camera; // transient command scratch shared by the producers
        list.words.clear();
        list.save(true);
        list.cmd(0xBA000020,0x000000F0);
        list.cmd(0xB9000020,0x005049D8); // translucent surface, Z compare, no Z write
        list.cmd(0xFCFFFFFF,0xFFFE793C); // shade RGB and alpha
        list.cmd(0xB6000000,0xFFFFFFFF); list.cmd(0xB7000000,0x205);
        list.cmd(0x04000000u|(32u<<17)|(vertices<<10)|(vertices*16-1),address);
        for (unsigned i=0;i<puffs;++i) {
            float side=i%2 ? 1.0f : -1.0f;
            uint32_t seed=hash(body*31+i);
            float age=std::fmod(seconds*2+(float(i/2)+float(seed&255)/512)/6,1.0f);
            float scatter=float((seed>>8)&255)/255-0.5f;
            float x=side*(86+age*32)+scatter*55*age;
            float y=8+(35+150*speed)*age*(1.6f-age);
            float z=-145-age*(165+850*speed);
            float radius=(12+age*(42+55*speed))*(0.85f+0.3f*intensity);
            unsigned alpha=unsigned(170*intensity*speed*(1-age)*std::min(age*18,1.0f));
            auto vertex=[&](unsigned k,float dx,float dy,float dz,unsigned opacity) {
                uint32_t v[4];
                encode({{x+dx,y+dy,z+dz},0xCADCE500u|opacity},v);
                store(ram,address+(i*5+k)*16,v,4);
            };
            vertex(0,0,0,0,alpha);
            vertex(1,-radius,0,0,0);
            vertex(2,0,radius,-radius*1.6f,0);
            vertex(3,radius,0,0,0);
            vertex(4,0,-radius,radius*1.6f,0);
            unsigned base=32+i*5;
            auto tri=[base](unsigned a,unsigned b) {
                return (base<<17)|((base+a)<<9)|((base+b)<<1);
            };
            list.cmd(0xB1000000u|tri(1,2),tri(2,3));
            list.cmd(0xB1000000u|tri(3,4),tri(4,1));
        }
        list.restore(true); list.cmd(0xB8000000);
        list.write(ram,address+list_at);
        block.generation=task.frame;
    }
    append(ram,address+list_at);
}

extern "C" void lambo_rain_road(uint8_t* ram,uint32_t record) {
    lambo::wdc::draw_actors(ram, record);
    unsigned s=settings(ram); int index=slot(ram);
    if (!s || index<0 || !native(record,64)) return;
    auto& task=tasks[index];
    auto found=segments.find(record);
    if (found!=segments.end() && found->second.frame[index]==task.frame) {
        if (found->second.target[index]) append(ram,found->second.target[index]);
        return;
    }
    if (task.records>=200) return;
    ++task.records;
    Segment& segment=current(ram,record,s,found);
    segment.frame[index]=task.frame; segment.target[index]=0;
    if (segment.vertices.empty() || !std::isfinite(seconds)) return;
    Buffer& buffer=segment.buffers[index];
    if (!fit(ram,index,buffer,buffer_bytes(segment))) return;
    animate(segment);
    emit(ram,buffer,segment);
    segment.target[index]=buffer.address+list_offset(segment);
    append(ram,segment.target[index]);
}

extern "C" uint32_t lambo_rain_sky(uint8_t* ram,int tile,int row,uint32_t original) {
    unsigned s=settings(ram);
    int track=half(ram,0x800CE794);
    if (!s || track<0 || track>=6 || tile<0 || tile>=8 || row<0 || row>1) return original;
    // Immutable once published: texture DMA may outlive several CPU frames.
    struct Sky { Buffer buffer; uint16_t generated=0; };
    static std::array<std::array<Sky,6>,2> skies;
    auto& sky=skies[(s&3)-1][track];
    if (!allocate(ram,sky.buffer,16*4096)) return original;
    const uint16_t bit=uint16_t(1u<<(row*8+tile));
    if (!(sky.generated&bit)) {
        bool mirror=(uint16_t(half(ram,0x80089054+track*4+row*2))&(1u<<tile))!=0;
        for (int y=0;y<32;++y) for (int x=0;x<64;++x)
            half(ram,sky.buffer.address+(row*8+tile)*4096+(y*64+x)*2)=int16_t(cloud_pixel(tile*64+(mirror?63-x:x),row*32+31-y,(s&3)==2));
        sky.generated|=bit; // publish only a fully written tile
    }
    return sky.buffer.address+(row*8+tile)*4096;
}

extern "C" uint32_t lambo_rain_cloud_tile(uint8_t* ram,int column,int row) {
    static std::array<std::array<Buffer,64>,8> tiles; // immutable, as above
    if (column<0 || column>=64 || row<0 || row>=8) return 0;
    Buffer& tile=tiles[row][column];
    if (tile.address) return tile.address;
    if (!allocate(ram,tile,4096)) return 0;
    for (int y=0;y<32;++y) for (int x=0;x<32;++x)
        word(ram,tile.address+uint32_t(y*32+x)*4)=int32_t(cloud_color(column*32+x,row*32+31-y));
    return tile.address;
}

namespace {
// One fixed-size camera buffer per view and task slot serves either style, so
// changing style between races never meets a smaller block.
constexpr uint32_t camera_capacity=0xC000;
// Width of the output in native pixels at 240 lines; RT64 widens views to it.
float output_width(float aspect) { return std::clamp(aspect*240,240.0f,1920.0f); }
// Native s15.16 matrix: sixteen integer halves, then sixteen fractions (row vectors).
void store_matrix(uint8_t* ram,uint32_t at,const std::array<float,16>& m) {
    for (int k=0;k<16;++k) {
        int32_t fixed=int32_t(m[k]*65536);
        half(ram,at+uint32_t(k)*2)=int16_t(fixed>>16);
        half(ram,at+32+uint32_t(k)*2)=int16_t(fixed&0xFFFF);
    }
}
// Modern camera rain: screen-space triangles in the view's own viewport and
// orthographic projection. RT64 draws rectangles on the native pixel grid
// (convertViewportRect rounds each edge to a whole pixel) but rasterizes
// triangles at output resolution, so only triangles keep sub-pixel streaks
// and soft drop edges. docs/rain.md, "Camera rain".
void modern_camera(uint8_t* ram,int index,int players,int player,unsigned s,float aspect) {
    // The view in native 320x240 pixels; 3P/4P quadrants are widened like the game's.
    float vx=0,vy=0,vw=320,vh=240;
    if (players==2) { vh=120; vy=float(player)*vh; }
    if (players>=3) { vw=160; vh=120; vx=float(player%2)*vw; vy=float(player/2)*vh; }
    const uint16_t origin=players>=3 ? G_EX_ORIGIN_WIDE : G_EX_ORIGIN_NONE;
    // RT64 keeps an orthographic view's aspect and widens it to the output.
    const float wide=vw*output_width(aspect)/320;
    static ScreenMesh mesh;
    screen_rain(wide,vh,player,seconds,flows[size_t(player)],float((s>>8)&127)/100,(s&0x10000)!=0,mesh);
    if (mesh.vertices.empty()) return;

    // Guest buffer, written in native word order through half()/store(): an
    // s15.16 projection and modelview (64 bytes each), a Vp (eight s16), the
    // vertices (16 bytes each), then the list. Too much geometry draws no rain.
    constexpr uint32_t projection=0,modelview=64,viewport=128,vertices=144,capacity=camera_capacity;
    const uint32_t list_at=vertices+uint32_t(mesh.vertices.size())*16;
    if (list_at>capacity) return;
    uint32_t buffer=allocate(ram,tasks[index].cameras[player],capacity);
    if (!buffer) return;

    List& list=tasks[index].camera;
    list.words.clear();
    list.save(false);
    list.extension(G_EX_PUSHSCISSOR_V1); list.extension(G_EX_PUSHGEOMETRYMODE_V1);
    list.extension(G_EX_PUSHVIEWPORT_V1); list.extension(G_EX_PUSHPROJMATRIX_V1);
    GfxCommand c[2]{};
    // Scissor to the view's part of the widened output.
    const uint16_t left=players>=3 && player%2 ? G_EX_ORIGIN_CENTER : G_EX_ORIGIN_LEFT;
    const uint16_t right=players>=3 && player%2==0 ? G_EX_ORIGIN_CENTER : G_EX_ORIGIN_RIGHT;
    gEXSetScissor(c,0,left,right,0,vy,0,vy+vh);
    list.ex(c[0]); list.ex(c[1]);
    gEXViewport(c,origin,buffer+viewport);
    list.ex(c[0]); list.ex(c[1]);
    list.cmd(0x01030040,buffer+projection); // G_MTX projection, load
    list.cmd(0x01060040,buffer+modelview);  // G_MTX modelview, load, push
    list.cmd(0xBA000020,0x000000F0);        // One cycle, no RGB or alpha dither.
    list.cmd(0xB9000020,0x00504240);        // Alpha blend, no depth.
    list.cmd(0xFCFFFFFF,0xFFFE793C);        // SHADE RGB and alpha.
    list.cmd(0xB6000000,0xFFFFFFFF); list.cmd(0xB7000000,0x00000204); // Smooth shade only.
    // Each vertex load fills slots 32..94, preserving the native F3DEX bank 0..31.
    constexpr uint32_t first_slot=32,batch_limit=63;
    uint32_t batch_first=0,batch_count=0;
    static std::vector<uint32_t> triangles;
    triangles.clear();
    auto flush=[&] {
        if (!batch_count) return;
        list.cmd(0x04000000u|(first_slot<<17)|(batch_count<<10)|(batch_count*16-1),
            buffer+vertices+batch_first*16);
        for (size_t t=0;t+1<triangles.size();t+=2) list.cmd(0xB1000000u|triangles[t],triangles[t+1]);
        if (triangles.size()&1) list.cmd(0xBF000000u,triangles.back());
        batch_first+=batch_count; batch_count=0; triangles.clear();
    };
    static_assert(screen_shape_vertices<=batch_limit,"a shape must fit one vertex load");
    for (const auto& shape:mesh.shapes) {
        if (shape.count>screen_shape_vertices) continue;
        if (batch_count+shape.count>batch_limit) flush();
        uint32_t base=first_slot+batch_count;
        for (uint32_t k=0;k+2<shape.index_count;k+=3) {
            const uint8_t* v=&mesh.indices[shape.first_index+k];
            triangles.push_back(((base+v[0])<<17)|((base+v[1])<<9)|((base+v[2])<<1));
        }
        batch_count+=shape.count;
    }
    flush();
    list.cmd(0xBD000000,0); // pop modelview
    list.extension(G_EX_POPPROJMATRIX_V1); list.extension(G_EX_POPVIEWPORT_V1);
    list.extension(G_EX_POPGEOMETRYMODE_V1); list.extension(G_EX_POPSCISSOR_V1);
    list.restore(false); list.cmd(0xB8000000);
    if (list_at+list.words.size()*8>capacity) {
        LAMBO_LOG("rain", "camera list exceeds its buffer (%zu vertices); no camera rain\n",mesh.vertices.size());
        return;
    }

    // Vertex units: 2048 per half view, so the projection is an exact 1/2048.
    const float ux=4096/vw,uy=4096/vh; // vertex units per native pixel
    std::array<float,16> m{};
    m[0]=m[5]=m[10]=1.0f/2048; m[15]=1;
    store_matrix(ram,buffer+projection,m);
    m[0]=m[5]=m[10]=1;
    store_matrix(ram,buffer+modelview,m);
    const int16_t vp[8]{int16_t(vw*2),int16_t(vh*2),0x1FF,0,int16_t((vx+vw/2)*4),int16_t((vy+vh/2)*4),0x1FF,0};
    for (int k=0;k<8;++k) half(ram,buffer+viewport+uint32_t(k)*2)=vp[k];
    for (size_t k=0;k<mesh.vertices.size();++k) {
        const ScreenVertex& v=mesh.vertices[k];
        auto position=[](float f) { return uint32_t(uint16_t(coordinate(std::clamp(f,-32767.0f,32767.0f)))); };
        const uint32_t words[4]{(position((v.x-wide/2)*ux)<<16)|position((vh/2-v.y)*uy),0,0,v.rgba};
        store(ram,buffer+vertices+uint32_t(k)*16,words,4);
    }
    list.write(ram,buffer+list_at);
    append(ram,buffer+list_at);
}
}

extern "C" void lambo_rain_camera(uint8_t* ram) {
    lambo::wdc::billboard_viewport(ram, false);
    float aspect=0;
    unsigned s=settings(ram,&aspect); int index=slot(ram);
    int players=half(ram,0x800CE6A4),player=half(ram,0x800CE6A6)-1;
    if (!s || index<0 || players<1 || players>4 || player<0 || player>=players || shelter(ram,s,player)) return;
    if ((s&3)==2) { modern_camera(ram,index,players,player,s,aspect); return; }
    // Retro: native-pixel rectangles. RT64 draws them on the 320x240 grid,
    // which is the chunky look this style asks for.
    float full_width=output_width(aspect);
    float x0=160-full_width/2,y0=0,w=full_width,h=240;
    if (players==2) { h=120; y0=player*h; }
    if (players>=3) { w=full_width/2; h=120; x0+=(player%2)*w; y0=(player/2)*h; }
    List& list=tasks[index].camera;
    list.words.clear(); list.words.reserve(camera_capacity/8+1);
    list.save(false); list.extension(G_EX_PUSHSCISSOR_V1);
    GfxCommand c[2]{};
    gEXSetScissor(c,0,G_EX_ORIGIN_LEFT,G_EX_ORIGIN_RIGHT,0,y0,0,y0+h);
    list.ex(c[0]); list.ex(c[1]);
    gEXSetRectAspect(c,G_EX_ASPECT_STRETCH); list.ex(c[0]);
    list.cmd(0xBA000020,0); list.cmd(0xB9000020,0x00504240);
    list.cmd(0xFCFFFFFF,0xFFFDF6FB); // PRIMITIVE RGB/alpha.
    auto rect=[&](float x,float y,float width,float height,uint32_t rgba) {
        float l=std::max(x,x0),t=std::max(y,y0),r=std::min(x+width,x0+w),b=std::min(y+height,y0+h);
        if (l>=r || t>=b) return;
        auto pack=[](float x,float y) { return (uint32_t(uint16_t(std::lround(x*4)))<<16)|uint16_t(std::lround(y*4)); };
        list.cmd(0xE7000000); list.cmd(0xFA000000,rgba);
        list.cmd((RT64_EXTENDED_OPCODE<<24)|G_EX_FILLRECT_V1,G_EX_ORIGIN_NONE|(G_EX_ORIGIN_NONE<<12));
        list.cmd(pack(l,t),pack(r,b));
    };
    float intensity=float((s>>8)&127)/100;
    int count=int(48*intensity);
    for (int i=0;i<count;++i) {
        uint32_t seed=hash(uint32_t(i+player*619));
        // Unwrapped race time, in doubles: these speeds share no period with the cycle.
        float y=float(std::floor(std::fmod(seed%1000/1000.0*h+race_time*140,h+20.0)-20));
        float x=float(std::floor(std::fmod((seed>>10)%1000/1000.0*w+race_time*9,double(w))));
        for (int j=0;j<2;++j) rect(x0+x+float(j),y0+y+float(j)*2,1,4,0xB6CBDD4Cu);
    }
    if (s&0x10000) for (int i=0;i<7;++i) {
        uint32_t seed=hash(uint32_t(i+player*239+900));
        float age=std::fmod(seconds+float(seed%1000)/100,10.0f);
        float x=x0+float((seed>>12)%1000)/1000*w;
        float y=y0+float((seed>>2)%1000)/1000*h+age*age*0.2f;
        float fade=std::min(age,1.0f)*std::min(10-age,1.0f)*intensity;
        rect(std::floor(x),std::floor(y),2,3,0xA6BBCD00u|uint32_t(70*fade));
    }
    gEXSetRectAspect(c,G_EX_ASPECT_AUTO); list.ex(c[0]);
    list.extension(G_EX_POPSCISSOR_V1); list.restore(false); list.cmd(0xB8000000);
    if (list.words.size()*8>camera_capacity) return;
    uint32_t buffer=allocate(ram,tasks[index].cameras[player],camera_capacity);
    if (!buffer) return;
    list.write(ram,buffer); append(ram,buffer);
}

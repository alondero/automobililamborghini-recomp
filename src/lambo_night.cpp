// USA game-thread producers. Each completed graphics task carries its own
// copy of car poses to HLE. Renderer workers never follow guest pointers.
#include "lambo_night.h"
#include "lambo_weather.h"
#include "lambo_vehicle.h"
#include "lambo_rain.h"
#include "librecomp/addresses.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace lambo::night {
namespace {
std::mutex frame_mutex;
std::array<Frame,2> pending;

uint32_t night_pixel(int x,int y,int circuit) {
    // Both axes are in panorama texels. Keep the cap rows free of stars,
    // since their edge texels extend all the way to the zenith and nadir.
    x &= 2047;
    const float bearing = float(x) * (6.2831853f / 2048);
    const float ridge = 183 + 7*std::sin(3*bearing+circuit) + 5*std::cos(7*bearing-circuit);
    const float haze = std::clamp(float(y)/ridge,0.0f,1.0f);
    const float cloud = std::max(0.0f,lambo::rain::cloud_level((x/4+83*circuit)%512,y/4,true)-6.2f);
    const uint32_t seed = lambo::rain::hash(uint32_t(x+2048*y+524288*circuit));
    const float dither = (seed & 255) / 256.0f;
    const float glow = haze*haze;
    int r=int(1+2*glow+cloud*1.0f+dither);
    int g=int(2+3*glow+cloud*1.1f+dither);
    int b=int(6+7*glow+cloud*1.4f+dither);
    if (y>=ridge) { r=1; g=2; b=4; }
    else if (y>2 && y+9<ridge) {
        if (seed%451==0 && cloud<1.8f) {
            r=30+int(seed%72); g=r+3; b=r+10;
        }
        // A small, fixed crescent. Panorama columns span 360 degrees.
        const float mx=float(x-412), my=float(y-103);
        const float limb=std::clamp(5.8f-std::hypot(mx,my),0.0f,1.0f);
        const float crescent=limb*std::clamp(std::hypot(mx+2.4f,my+1.2f)-4.8f,0.0f,1.0f);
        r+=int(125*crescent); g+=int(136*crescent); b+=int(142*crescent);
    }
    return (uint32_t(r)<<24)|(uint32_t(g)<<16)|(uint32_t(b)<<8)|255;
}

}
uint32_t sky_color(int x, int y, int circuit) { return night_pixel(x, y, circuit); }

void publish(uint8_t* rdram, int slot) {
    Frame frame;
    const lambo::weather::State weather = lambo::weather::now(rdram).state;
    const lambo::weather::Light light = lambo::weather::light(weather);
    frame.sun_height = lambo::weather::sun_height(weather);
    frame.active = light.changed;
    frame.ambient = light.ambient;
    frame.lamps = light.lamps;
    if (frame.lamps > 0) {
        for (unsigned i = 0; i < LAMBO_VEHICLE_CAPACITY && frame.count < frame.cars.size(); ++i) {
            const gpr at = int32_t(LAMBO_VEHICLE_BASE + i*sizeof(LamboVehicleRecord));
            if (!(MEM_H(offsetof(LamboVehicleRecord, flags), at) & 8) || MEM_H(offsetof(LamboVehicleRecord, channel), at) < 1) continue;
            auto number = [&](int offset) {
                float value;
                std::memcpy(&value, &MEM_W(offset, at), sizeof(value));
                return value;
            };
            // USA constructor 0x800128CC..12928 stores sin/cos in +40/+44.
            // Centimetres to renderer world units, as in the native model matrix.
            Car car{number(offsetof(LamboVehicleRecord, position[0]))*0.01f,
                    number(offsetof(LamboVehicleRecord, position[1]))*0.01f,
                    number(offsetof(LamboVehicleRecord, position[2]))*0.01f,
                    number(offsetof(LamboVehicleRecord, facing_x)),
                    number(offsetof(LamboVehicleRecord, facing_z))};
            const float length = std::hypot(car.forward_x,car.forward_z);
            if (!(length > 0.5f && length < 1.5f) || !std::isfinite(car.x) ||
                !std::isfinite(car.y) || !std::isfinite(car.z)) continue;
            car.forward_x /= length;
            car.forward_z /= length;
            frame.cars[frame.count++] = car;
        }
    }
    std::lock_guard lock(frame_mutex);
    pending[slot] = frame;
}

Frame take(uint32_t root) {
    // OSTask.data_ptr is task + 0x1C0. Native task stride is 0x7A50.
    const uint32_t address = root & 0x1fffffffu;
    const int slot = address == 0xbf400 ? 0 : address == 0xc6e50 ? 1 : -1;
    if (slot < 0) return {};
    std::lock_guard lock(frame_mutex);
    Frame frame = pending[slot];
    pending[slot] = {};
    return frame;
}

// Immutable RGBA8888 tiles. Cap rows extend to infinity in the guest sky.
uint32_t sky_tile(uint8_t* rdram, int column, int row, int circuit) {
    static uint32_t tiles[6][8][64]{};
    if (circuit < 0 || circuit >= 6 || row < 0 || row >= 8 || column < 0 || column >= 64) return 0;
    uint32_t& address = tiles[circuit][row][column];
    if (address) return address;
    auto* allocation = static_cast<uint8_t*>(recomp::alloc(rdram,4096));
    if (!allocation) return 0;
    address = 0x80000000u + uint32_t(allocation-rdram);
    for (int y=0; y<32; ++y) for (int x=0; x<32; ++x) {
        MEM_W((32*y+x)*4,int32_t(address)) = int32_t(night_pixel(column*32+x,row*32+31-y,circuit));
    }
    return address;
}
}

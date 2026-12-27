#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

alignas(16) static unsigned char guest[0x1650000];
#define XBOX_PTR(address) (guest + (address))
#define MEM8(address) (*XBOX_PTR(address))
#define MEM16(address) (*reinterpret_cast<uint16_t *>(XBOX_PTR(address)))
#define MEM32(address) (*reinterpret_cast<uint32_t *>(XBOX_PTR(address)))
#define MEMF(address) (*reinterpret_cast<float *>(XBOX_PTR(address)))
#include "combat_remains.inc"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main()
{
    for (unsigned kind=1; kind<=3; ++kind) {
        float age=0;
        for (int i=1; i<=1200; ++i) {
            age=blood_pool_age(age+.5f,300,.5f,kind);
            if (i<=300 || (kind==1 && i<=360)) CHECK(age==i*.5f);
        }
        CHECK(fabsf(age-300)<.02f);
    }
    CHECK(blood_pool_age(267,300,0,1)==267);
    CHECK(blood_pool_age(267,300,1,0)==267);
    CHECK(blood_pool_age(267,300,1,4)==267);

    // A vertical limb has no horizontal direction to normalize.
    const float probes[]={2,-3,2, 2,5,2};
    memcpy(XBOX_PTR(64),probes,sizeof probes);
    MEM32(0x16048B8)=0x163E730;
    MEM32(0x16048BC)=128;
    MEM32(0x1645654)=256;
    MEM8(257)=42;
    MEM16(128+0x24)=16;
    for (int i=0; i<16; i+=5) MEMF(0x1604820+4*i)=1;
    for (int i=0; i<=landed_capacity; ++i) {
        MEM8(0x16048B0)=uint8_t(i);
        land_limb(64,7);
        tick_landed_limbs(1);
    }
    CHECK(landed_cursor==1);
    CHECK(landed_limbs[1].part==1);
    const auto &last=landed_limbs[0];
    CHECK(last.part==landed_capacity);
    MEM16(128+0x24)=0;
    MEM32(0x16048BC)=0;
    landed_transform(&last,512,608);
    landed_draw_args(&last,640,512);
    CHECK(MEM32(640)==512 && MEM16(648)==16 && MEM16(640+0x22)==42);
    CHECK(MEM8(640+0x2C)==landed_capacity);
    for (int i=0; i<6; i+=3) {
        const float y=probes[i]*MEMF(516)+probes[i+1]*MEMF(532)+probes[i+2]*MEMF(548)+MEMF(564);
        CHECK(fabsf(y-8)<.001f);
    }
    tick_landed_limbs(0);
    CHECK(last.remaining==299);
    tick_landed_limbs(298.5f);
    CHECK(last.remaining==.5f && landed_limbs[1].remaining<=0);
    tick_landed_limbs(.5f);
    CHECK(last.remaining==0);
    clear_landed_limbs();
    CHECK(!landed_cursor && !last.model);
    return 0;
}

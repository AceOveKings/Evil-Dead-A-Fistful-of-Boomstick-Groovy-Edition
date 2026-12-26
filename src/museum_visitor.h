#pragma once
#include <algorithm>
#include <cmath>

// The tour moves independently of the campaign's armed character controller.
// Pose only the queued 40-joint Ash skin, using its bind pivots in model units.
// All outfits share this skeleton. Local +X is Ash's left, +Z is forward.
struct MuseumVisitor {
    struct V {
        float x,y,z;
        V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
        V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
        V operator*(float a) const { return {x*a,y*a,z*a}; }
        float dot(V b) const { return x*b.x+y*b.y+z*b.z; }
        V cross(V b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
        float length() const { return std::sqrt(dot(*this)); }
        V unit() const { return *this*(1.f/std::max(.0001f,length())); }
    };

    // Write a rigid 3x4 skin matrix mapping a rest joint to a posed joint.
    // Rotate along the shortest arc between the two limb directions.
    static void joint(float *out,V rest,V at,V from={0,1,0},V to={0,1,0}) {
        const V a=from.unit(), b=to.unit(), k=a.cross(b);
        const float h=1.f/std::max(.001f,1.f+a.dot(b));
        const auto turn=[&](V p) { return p+k.cross(p)+k.cross(k.cross(p))*h; };
        const V x=turn({1,0,0}),y=turn({0,1,0}),z=turn({0,0,1}),d=at-turn(rest);
        const float m[]={x.x,y.x,z.x,d.x, x.y,y.y,z.y,d.y, x.z,y.z,z.z,d.z};
        std::copy_n(m,12,out);
    }

    bool tracking{};
    float lastX{},lastZ{},phase{},side{},forward{};

    // Measure actual travel once per simulation step, including the custom
    // stairs. Blocked movement and turning in place should leave the feet still.
    void advance(float x,float z,float yaw,float dt) {
        const float dx=x-lastX,dz=z-lastZ,ds=std::hypot(dx,dz);
        lastX=x;lastZ=z;
        if (!tracking || ds>8.f || dt<=0.f) {
            tracking=true;
            side=forward=phase=0.f;
            return;
        }
        const float s=std::sin(yaw),c=std::cos(yaw);
        const float gain=-std::expm1(-dt/.078f),distance=std::max(36.f*dt,ds);
        side+=gain*((dx*c+dz*s)/distance-side);
        forward+=gain*((dx*s-dz*c)/distance-forward);
        phase=std::remainder(phase+ds*(6.2831853f/22.f),6.2831853f);
    }

    template<class Floor> void pose(float *bones,Floor floor) const {
        const float motion=std::hypot(side,forward),stride=std::sin(phase),lift=std::cos(phase);
        const V sway={-.12f*motion*lift,floor(0.f,.55f)-.08f-motion*(.11f+.28f*stride*stride),.07f};
        // Keep the neckline behind the lower edge of the view even on a long
        // stride. The camera itself never inherits the sway or the gait.
        joint(bones,{},sway);
        for (int i=1;i<40;++i) std::copy_n(bones,12,bones+12*i);
        for (int leg=0;leg<2;++leg) {
            const float sign=leg ? -1.f : 1.f;
            const float swing=sign*stride;
            const float raised=std::max(0.f,sign*lift);
            // Relax the weapon grip down beside the thigh, with the arms
            // swinging opposite the corresponding legs.
            const int arm=leg ? 28 : 9;
            const V shoulder={sign*1.04f,9.27f,leg ? -.18f : -.26f};
            const V elbow={sign*2.57f,9.15f,-.36f};
            const V upper={sign*.47f,-1.45f,-.22f-.34f*swing*forward};
            const V lower={sign*.24f,-1.65f,.20f-.48f*swing*forward};
            joint(bones+arm*12,shoulder,shoulder+sway,elbow-shoulder,upper);
            joint(bones+(arm+1)*12,elbow,shoulder+sway+upper,{sign*1.7f,-.10f,.13f},lower);
            for (int i=arm+2;i<(leg ? 31 : 27);++i)
                std::copy_n(bones+(arm+1)*12,12,bones+i*12);

            const V hip={leg ? -.69f : .64f,6.36f,-.04f};
            const V knee={sign*.94f,3.77f,.03f};
            const V ankle={leg ? -1.34f : 1.31f,leg ? .534f : .52f,-.566f};
            const V start=hip+sway;
            V foot=ankle+V{-.11f*sign+.56f*swing*side,.78f*motion*raised*raised,
                           .55f+2.24f*swing*forward};
            foot.y+=floor(foot.x,foot.z+.55f);

            // Solve the knee toward the front, keeping both limb lengths
            // fixed. A foot at full extension comes off the floor naturally.
            const float thigh=(knee-hip).length(),shin=(ankle-knee).length();
            const V axis=(foot-start).unit();
            const float reach=std::max(shin-thigh+.002f,std::min((foot-start).length(),thigh+shin-.002f));
            const float along=(thigh*thigh-shin*shin+reach*reach)/(2.f*reach);
            const V bend=(V{0,0,1}-axis*axis.z).unit();
            const V mid=start+axis*along+bend*std::sqrt(std::max(0.f,thigh*thigh-along*along));
            foot=start+axis*reach;
            float *m=bones+12*(leg ? 36 : 32);
            joint(m,hip,start,knee-hip,mid-start);
            joint(m+12,knee,mid,ankle-knee,foot-mid);
            joint(m+24,ankle,foot,{0,0,1},{.10f*sign,.12f*raised*swing*forward,1});
            std::copy_n(m+24,12,m+36);
        }
    }
};

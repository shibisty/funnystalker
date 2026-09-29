// Сравнение пределов сустава full (jtJoint) ODE (как CPHJoint::CreateFullControl) и Jolt (net263)
#include "Common/Common.hpp"
#include <ode/ode.h>
#include "joint.h"
#include "xrCore/xrCore.h"
#include "xrPhysics/jolt/JoltWorld.h"
#include <cstdio>
#include <cmath>
#include <random>
#include <vector>
#include <algorithm>
using namespace ph;
static const Fvector B[3] = {{1,0,0},{0,1,0},{0,0,1}};
struct Case { int perm[3]; float lo[3], hi[3]; Fvector torque; };
// ориентация ребёнка относительно родителя (родитель неподвижен, единичный): матрица 3x3
struct M3 { float m[9]; };
static float angle_between(const M3& a, const M3& b){ // угол R_a^T R_b
    float tr=0; for(int i=0;i<3;i++) for(int k=0;k<3;k++) tr += a.m[k*3+i]*b.m[k*3+i];
    float c=(tr-1)/2; c=std::max(-1.f,std::min(1.f,c)); return std::acos(c)*57.29578f; }
static M3 ode_run(const Case& cs, float out_ang[3]){
    dWorldID w=dWorldCreate(); dWorldSetGravity(w,0,0,0);
    dBodyID p=dBodyCreate(w), c=dBodyCreate(w);
    dMass m; dMassSetBoxTotal(&m, 1000.f, 0.3f,0.3f,0.3f); dBodySetMass(p,&m); dBodySetPosition(p,0,0.2f,0);
    dMassSetBoxTotal(&m, 3.f, 0.1f,0.4f,0.1f); dBodySetMass(c,&m); dBodySetPosition(c,0,-0.2f,0);
    dJointID fx=dJointCreateFixed(w,0); dJointAttach(fx,p,0); dJointSetFixed(fx);
    dJointID ball=dJointCreateBall(w,0); dJointAttach(ball,p,c); dJointSetBallAnchor(ball,0,0,0);
    dJointID am=dJointCreateAMotor(w,0); dJointSetAMotorMode(am,dAMotorEuler); dJointSetAMotorNumAxes(am,3); dJointAttach(am,p,c);
    const Fvector a0=B[cs.perm[0]], a2=B[cs.perm[2]];
    dJointSetAMotorAxis(am,0,1,a0.x,a0.y,a0.z);
    dJointSetAMotorAxis(am,2,2,a2.x,a2.y,a2.z);
    dJointSetAMotorParam(am,dParamLoStop,cs.lo[0]); dJointSetAMotorParam(am,dParamHiStop,cs.hi[0]);
    dJointSetAMotorParam(am,dParamLoStop2,cs.lo[1]); dJointSetAMotorParam(am,dParamHiStop2,cs.hi[1]);
    dJointSetAMotorParam(am,dParamLoStop3,cs.lo[2]); dJointSetAMotorParam(am,dParamHiStop3,cs.hi[2]);
    for(int i=0;i<300;i++){ const dReal* wv=dBodyGetAngularVel(c);
        dBodyAddTorque(c, cs.torque.x-0.6f*wv[0], cs.torque.y-0.6f*wv[1], cs.torque.z-0.6f*wv[2]);
        dWorldStep(w,0.01f); }
    const dReal* R=dBodyGetRotation(c); M3 r; for(int i=0;i<3;i++) for(int k=0;k<3;k++) r.m[i*3+k]=R[i*4+k];
    for(int i=0;i<3;i++) out_ang[i]=((dxJointAMotor*)am)->angle[i];
    dWorldDestroy(w); return r; }
static void ode_angles_of(const Case& cs, const M3& r, float out[3]){
    dWorldID w=dWorldCreate(); dBodyID p=dBodyCreate(w), c=dBodyCreate(w);
    dJointID am=dJointCreateAMotor(w,0); dJointSetAMotorMode(am,dAMotorEuler); dJointSetAMotorNumAxes(am,3); dJointAttach(am,p,c);
    const Fvector a0=B[cs.perm[0]], a2=B[cs.perm[2]];
    dJointSetAMotorAxis(am,0,1,a0.x,a0.y,a0.z); dJointSetAMotorAxis(am,2,2,a2.x,a2.y,a2.z);
    dMatrix3 R; for(int i=0;i<3;i++){ for(int k=0;k<3;k++) R[i*4+k]=r.m[i*3+k]; R[i*4+3]=0; }
    dBodySetRotation(c,R); dWorldStep(w,1e-6f);
    for(int i=0;i<3;i++) out[i]=((dxJointAMotor*)am)->angle[i];
    dWorldDestroy(w); }
static float violation(const Case& cs, const float a[3]){ float v=0; for(int i=0;i<3;i++){ v=std::max(v, cs.lo[i]-a[i]); v=std::max(v, a[i]-cs.hi[i]); } return v*57.29578f; }
static M3 jolt_run(const Case& cs, Fvector& ang){
    WorldDesc wd; wd.gravity.set(0,0,0); auto w=create_jolt_world(wd);
    RigidDesc rd; SubShape s; s.shape=ShapeType::box; s.half_extents.set(0.05f,0.2f,0.05f); rd.shapes.push_back(s);
    rd.position.set(0,-0.2f,0); rd.mass=3.f; rd.linear_damping=0; rd.angular_damping=0; rd.max_angular_velocity=100.f;
    BodyId c=w->create_rigid(rd);
    JointDesc jd; jd.body2=c; jd.type=JointType::full; jd.anchor.set(0,0,0); jd.axis0=B[cs.perm[0]]; jd.axis2=B[cs.perm[2]];
    for(int i=0;i<3;i++){ jd.limits[i].limited=true; jd.limits[i].lo=cs.lo[i]; jd.limits[i].hi=cs.hi[i]; }
    JointId j=w->create_joint(jd);
    for(int i=0;i<300;i++){ Fvector wv; w->get_angular_velocity(c,wv); Fvector t; t.set(cs.torque).mad(wv,-0.6f); w->add_torque(c,t); w->step(0.01f); }
    Fquaternion q; w->get_rotation(c,q); // соглашение Jolt: v' = q v q^-1 (x,y,z,w)
    w->joint_angles(j, ang);
    // матрица поворота из q (столбцовое: R v)
    const float x=q.x,y=q.y,z=q.z,W=q.w; M3 r;
    r.m[0]=1-2*(y*y+z*z); r.m[1]=2*(x*y-z*W); r.m[2]=2*(x*z+y*W);
    r.m[3]=2*(x*y+z*W); r.m[4]=1-2*(x*x+z*z); r.m[5]=2*(y*z-x*W);
    r.m[6]=2*(x*z-y*W); r.m[7]=2*(y*z+x*W); r.m[8]=1-2*(x*x+y*y);
    return r; }
int single(){
    const float lo[3]={-0.2f,-0.2f,-0.2f}, hi[3]={0.8f,0.8f,0.8f};
    for(int ax=0; ax<3; ax++) for(int sg=-1; sg<=1; sg+=2){
        Case cs; cs.perm[0]=0; cs.perm[1]=2; cs.perm[2]=1; // ось0 = X, ось2 = Y, ось1 = Y x X = -Z
        for(int i=0;i<3;i++){ cs.lo[i]= i==ax?lo[i]:0; cs.hi[i]= i==ax?hi[i]:0; }
        Fvector a1; a1.set(0,0,-1); Fvector axw = ax==0?B[0]:(ax==2?B[1]:a1);
        cs.torque.set(axw).mul(5.f*sg);
        float oa[3]; M3 a=ode_run(cs,oa); Fvector ja; M3 b=jolt_run(cs,ja); float jo[3]; ode_angles_of(cs,b,jo);
        printf("axis %d torque %+d: ODE angles %.2f %.2f %.2f | Jolt (ODE sense) %.2f %.2f %.2f | diff %.1f\n",ax,sg,oa[0],oa[1],oa[2],jo[0],jo[1],jo[2],angle_between(a,b));
    }
    return 0; }
int main(int argc,char**argv){ if(argc>1 && argv[1][0]=='s') return single();
    std::mt19937 rng(7); std::uniform_real_distribution<float> U(0,1);
    const int perms[3][3]={{2,0,1},{2,1,0},{0,2,1}};
    std::vector<float> errs, vod, vjo; int n=argc>1?atoi(argv[1]):60;
    for(int k=0;k<n;k++){
        Case cs; const int* pp=perms[k%3]; for(int i=0;i<3;i++) cs.perm[i]=pp[i];
        for(int i=0;i<3;i++){ float r= (i==0 && U(rng)<0.5f)?0.f: (0.2f+U(rng)*1.3f); float mid=(U(rng)-0.5f)*r; cs.lo[i]=std::min(0.f,mid-r/2); cs.hi[i]=std::max(0.f,mid+r/2);}
        float th=U(rng)*6.283f, ph=std::acos(2*U(rng)-1); cs.torque.set(std::sin(ph)*std::cos(th),std::cos(ph),std::sin(ph)*std::sin(th)); cs.torque.mul(k%2?20.f:3.f);
        float oa[3]; M3 a=ode_run(cs,oa); Fvector ja; M3 b=jolt_run(cs,ja);
        float e=angle_between(a,b); errs.push_back(e);
        float jo[3]; ode_angles_of(cs,b,jo); float vo=violation(cs,oa), vj=violation(cs,jo); vod.push_back(vo); vjo.push_back(vj);
        if(e>5.f || argc>2) printf("case %2d perm %d%d%d lo %5.2f %5.2f %5.2f hi %5.2f %5.2f %5.2f T %5.1f %5.1f %5.1f: diff %6.2f deg | ode eul %.2f %.2f %.2f (viol %.1f) jolt eul %.2f %.2f %.2f (viol %.1f)\n",k,pp[0],pp[1],pp[2],cs.lo[0],cs.lo[1],cs.lo[2],cs.hi[0],cs.hi[1],cs.hi[2],cs.torque.x,cs.torque.y,cs.torque.z,e,oa[0],oa[1],oa[2],vo,jo[0],jo[1],jo[2],vj);
    }
    std::sort(errs.begin(),errs.end()); printf("cases %zu: diff median %.2f deg, p90 %.2f, max %.2f\n",errs.size(),errs[errs.size()/2],errs[errs.size()*9/10],errs.back()); std::sort(vod.begin(),vod.end()); std::sort(vjo.begin(),vjo.end()); printf("limit violation (ODE euler sense), deg: ODE median %.2f p90 %.2f max %.2f | Jolt median %.2f p90 %.2f max %.2f\n", vod[vod.size()/2], vod[vod.size()*9/10], vod.back(), vjo[vjo.size()/2], vjo[vjo.size()*9/10], vjo.back());
}

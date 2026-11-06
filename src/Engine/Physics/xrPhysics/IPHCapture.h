#pragma once

class IPhysicsShellHolder;

class XR_NOVTABLE IPHCapture
{
public:
    virtual bool Failed() = 0;
    virtual void RemoveConnection(IPhysicsShellHolder* O) = 0;
    virtual void Release() = 0;
    // net282: что сейчас держит (тянет или схватил) - иначе nullptr; персонаж на Jolt с ним не
    // сталкивается (у ODE - колбэк контакта захвата)
    virtual IPhysicsShellHolder* CapturedObject() { return nullptr; }

protected:
    virtual ~IPHCapture() = 0;
};

inline IPHCapture::~IPHCapture() = default;

class IPHCharacter; // net240: было CPHCharacter
struct NearestToPointCallback;
XRPHYSICS_API IPHCapture* phcapture_create(
    IPHCharacter* ch, IPhysicsShellHolder* object, NearestToPointCallback* cb /*=0*/);
XRPHYSICS_API IPHCapture* phcapture_create(IPHCharacter* ch, IPhysicsShellHolder* object, u16 element);
XRPHYSICS_API void phcapture_destroy(IPHCapture*& c);
// net282: obj держит захват персонажа capturer
bool ph_captured_by(IPhysicsShellHolder* capturer, IPhysicsShellHolder* obj);

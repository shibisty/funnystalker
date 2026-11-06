#pragma once

#include "Core/xrCore/common/Noncopyable.hpp"
#include "ThreadSafety.h" // net771 (E6)

#include "Lock.hpp" // net771: полный тип - для аннотации XR_ACQUIRE(SyncObject)

class XR_SCOPED_CAPABILITY XRCORE_API ScopeLock : Noncopyable
{
    Lock* syncObject;

public:
    ScopeLock(Lock* SyncObject) XR_ACQUIRE(SyncObject);
    ~ScopeLock() XR_RELEASE();
};

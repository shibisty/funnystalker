#ifndef StatGraphRender_included
#define StatGraphRender_included
#pragma once

struct StatGraphData;   // Include/xrEngine/StatGraphData.h

class IStatGraphRender
{
public:
    virtual ~IStatGraphRender() { ; }
    virtual void Copy(IStatGraphRender& _in) = 0;

    virtual void OnDeviceCreate() = 0;
    virtual void OnDeviceDestroy() = 0;

    virtual void OnRender(StatGraphData& owner) = 0;
};

#endif //	StatGraphRender_included

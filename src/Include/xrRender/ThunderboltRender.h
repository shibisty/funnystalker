#ifndef ThunderboltRender_included
#define ThunderboltRender_included
#pragma once

struct ThunderboltData;   // Include/xrEngine/ThunderboltData.h

class IThunderboltRender
{
public:
    virtual ~IThunderboltRender() { ; }
    virtual void Copy(IThunderboltRender& _in) = 0;

    virtual void Render(ThunderboltData& owner) = 0;
};

#endif //	ThunderboltRender_included

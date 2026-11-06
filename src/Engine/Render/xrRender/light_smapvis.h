#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class smapvis : public R_feedback
{
public:
    enum
    {
        state_counting = 0,
        state_working = 1,
        state_usingTC = 3,
    } state;
    xr_vector<dxRender_Visual*> invisible;

    u32 frame_sleep;
    u32 test_count;
    u32 test_current;
    dxRender_Visual* testQ_V{};
    u32 testQ_id{};
    u32 testQ_frame{};
    // true between occq_end() and the matching occq_get()/occq_cancel().
    // testQ_id alone cannot serve as the flag: 0 is a valid query id.
    bool testQ_pending{};
    int id{-1};

public:
    smapvis();
    ~smapvis();

    void invalidate();
    void begin(); // should be called before 'marker++' and before graph-build
    void end();
    void mark();
    void flushoccq(); // should be called when no rendering of light is supposed

    void resetoccq();

    // give an outstanding query back to the pool when its result is not wanted
    void reclaimoccq();

    IC bool sleep() { return RHost().Frame().dwFrame > frame_sleep; }
    virtual void rfeedback_static(dxRender_Visual* V) override;
};
} // namespace xray::render::RENDER_NAMESPACE

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Engine/xrEngine/IGame_Level.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "Core/xrCore/net/NET_Client.h" // net190: транспорт GNS - на всех платформах (net175)
#include "Engine/xrEngine/StatGraph.h"
#include "xrMessages.h"
#include "alife_space.h"
#include "Core/xrCore/xrDebug.h"
#include "server/xrServer.h"
#include "GlobalFeelTouch.hpp"
#include "level/network/Level_network_map_sync.h"
#include "net/secure_messaging.h"
#include "net/traffic_optimization.h"

class CHUDManager;
class CParticlesObject;
class xrServer;
class game_cl_GameState;
class NET_Queue_Event;
class CSE_Abstract;
class CSpaceRestrictionManager;
class CSeniorityHierarchyHolder;
class CClientSpawnManager;
class CGameObject;
class CAutosaveManager;
class CPHCommander;
class CLevelDebug;
class LevelGraphDebugRender;
class CLevelSoundManager;
class CGameTaskManager;
class CZoneList;
class CStreamReader;

#ifdef DEBUG
class CDebugRenderer;
#endif

extern ENGINE_API float g_fov;

const int maxRP = 64;
const int maxTeams = 32;

class CFogOfWarMngr;
class CBulletManager;
class CMapManager;

namespace file_transfer
{
class client_site;
}

class CLevel : public IGame_Level, public IPureClient
{
public:
    struct AIStatistics
    {
        CStatTimer Think; // thinking
        CStatTimer Range; // query: range
        CStatTimer Path; // query: path
        CStatTimer Node; // query: node
        CStatTimer Vis; // visibility detection - total
        CStatTimer VisQuery; // visibility detection - portal traversal and frustum culling
        CStatTimer VisRayTests; // visibility detection - ray casting
        CStatTimer LuaGC; // LuaJIT Garbage collector

        AIStatistics() { FrameStart(); }
        void FrameStart()
        {
            Think.FrameStart();
            Range.FrameStart();
            Path.FrameStart();
            Node.FrameStart();
            Vis.FrameStart();
            VisQuery.FrameStart();
            VisRayTests.FrameStart();
            LuaGC.FrameStart();
        }

        void FrameEnd()
        {
            Think.FrameEnd();
            Range.FrameEnd();
            Path.FrameEnd();
            Node.FrameEnd();
            Vis.FrameEnd();
            VisQuery.FrameEnd();
            VisRayTests.FrameEnd();
            LuaGC.FrameEnd();
        }
    };
    AIStatistics AIStats;
    XRGAMEPLAY_API void ClearAllObjects();

protected:
    typedef IGame_Level inherited;
    CLevelSoundManager* m_level_sound_manager = nullptr;
    CSpaceRestrictionManager* m_space_restriction_manager = nullptr;
    CSeniorityHierarchyHolder* m_seniority_hierarchy_holder = nullptr;
    CClientSpawnManager* m_client_spawn_manager = nullptr;
    CAutosaveManager* m_autosave_manager = nullptr;
#ifdef DEBUG
    LevelGraphDebugRender* levelGraphDebugRender = nullptr;
    CDebugRenderer* m_debug_renderer = nullptr;
#endif
    CPHCommander* m_ph_commander = nullptr;
    CPHCommander* m_ph_commander_scripts = nullptr;

    // Local events
    EVENT eChangeRP;
    EVENT eDemoPlay;
    EVENT eChangeTrack;
    EVENT eEnvironment;
    EVENT eEntitySpawn;

    // Statistics
    CStatGraph* pStatGraphS = nullptr;
    u32 m_dwSPC; // SendedPacketsCount
    u32 m_dwSPS; // SendedPacketsSize
    CStatGraph* pStatGraphR = nullptr;
    u32 m_dwRPC; // ReceivedPacketsCount
    u32 m_dwRPS; // ReceivedPacketsSize

private:
    struct ClientStatistics
    {
        CStatTimer ClientSend;
        CStatTimer ClientRecv;
        CStatTimer ClientCompressor;
        // dbg stats
        CStatTimer ClientSendInternal;
        CStatTimer BulletManagerCommit;

        ClientStatistics() { FrameStart(); }
        void FrameStart()
        {
            ClientSend.FrameStart();
            ClientRecv.FrameStart();
            ClientCompressor.FrameStart();
            ClientSendInternal.FrameStart();
            BulletManagerCommit.FrameStart();
        }

        void FrameEnd()
        {
            ClientSend.FrameEnd();
            ClientRecv.FrameEnd();
            ClientCompressor.FrameEnd();
            ClientSendInternal.FrameEnd();
            BulletManagerCommit.FrameEnd();
        }
    };
    ClientStatistics stats;

public:
#ifdef DEBUG
    CLevelDebug* m_level_debug = nullptr;
#endif
    // Network
    XRGAMEPLAY_API u32 GetInterpolationSteps();
    void SetInterpolationSteps(u32 InterpSteps);
    XRGAMEPLAY_API bool InterpolationDisabled();
    XRGAMEPLAY_API void ReculcInterpolationSteps();
    u32 GetNumCrSteps() const { return m_dwNumSteps; }
    XRGAMEPLAY_API void SetNumCrSteps(u32 NumSteps);
    XRGAMEPLAY_API static void PhisStepsCallback(u32 Time0, u32 Time1);
    bool In_NetCorrectionPrediction() { return m_bIn_CrPr; }

    XRGAMEPLAY_API void OnMessage(void* data, u32 size) override;
    XRGAMEPLAY_API void OnInvalidHost() override;
    XRGAMEPLAY_API void OnInvalidPassword() override;
    XRGAMEPLAY_API void OnSessionFull() override;
    XRGAMEPLAY_API void OnConnectRejected() override;

private:
    XRGAMEPLAY_API void OnSecureMessage(NET_Packet& P);
    XRGAMEPLAY_API void OnSecureKeySync(NET_Packet& P);
    XRGAMEPLAY_API void SecureSend(NET_Packet& P, u32 dwFlags = 0x0008 /*DPNSEND_GUARANTEED*/, u32 dwTimeout = 0);
    secure_messaging::key_t m_secret_key;
    bool m_bNeed_CrPr = false;
    u32 m_dwNumSteps = 0;
    u32 m_crpr_empty_calls = 0; // net322: коррекция-предсказание без объектов - пропущена
    bool m_bIn_CrPr = false;
    xr_vector<CGameObject*> pObjects4CrPr;
    xr_vector<CGameObject*> pActors4CrPr;
    IGameObject* pCurrentControlEntity = nullptr;
    xrServer::EConnect m_connect_server_err = xrServer::ErrNoError;

public:
    XRGAMEPLAY_API void AddObject_To_Objects4CrPr(CGameObject* pObj);
    XRGAMEPLAY_API void AddActor_To_Actors4CrPr(CGameObject* pActor);
    XRGAMEPLAY_API void RemoveObject_From_4CrPr(CGameObject* pObj);
    IGameObject* CurrentControlEntity() const { return pCurrentControlEntity; }
    void SetControlEntity(IGameObject* O) { pCurrentControlEntity = O; }

private:
    XRGAMEPLAY_API void make_NetCorrectionPrediction();
    u32 m_dwDeltaUpdate = 0;
    u32 m_dwLastNetUpdateTime = 0;
    XRGAMEPLAY_API void UpdateDeltaUpd(u32 LastTime);
    XRGAMEPLAY_API void BlockCheatLoad();
    XRGAMEPLAY_API bool Connect2Server(const char* options);

private:
    bool m_bConnectResultReceived;
    bool m_bConnectResult;
    xr_string m_sConnectResult;

public:
    XRGAMEPLAY_API void OnBuildVersionChallenge();
    XRGAMEPLAY_API void OnConnectResult(NET_Packet* P);
    // Static particles
    using POVec = xr_vector<CParticlesObject*>;
    POVec m_StaticParticles;
    game_cl_GameState* game = nullptr;
    bool m_bGameConfigStarted = false;
    bool game_configured = false;
    NET_Queue_Event* game_events = nullptr;
    xr_deque<CSE_Abstract*> game_spawn_queue;
    xrServer* Server = nullptr;
    GlobalFeelTouch m_feel_deny;
    CZoneList* hud_zones_list = nullptr;
    XRGAMEPLAY_API CZoneList* create_hud_zones_list();

private:
    // preload sounds registry
    using SoundRegistryMap = xr_map<shared_str, ref_sound>;
    SoundRegistryMap sound_registry;

public:
    XRGAMEPLAY_API void PrefetchSound(const char* name);
    // SDK: build+cache an NPC voice sound collection ahead of time (under the
    // loading screen) so the first NPC going online does not build 569 of them
    // mid-frame. Cache key is {sound_prefix, player_prefix, max_count, type}.
    XRGAMEPLAY_API void PrefetchSoundCollection(const char* sound_prefix, const char* player_prefix, u32 max_count, u32 type);

protected:
    bool net_start_result_total;
    bool connected_to_server;
    bool deny_m_spawn; // only for debug...
    bool sended_request_connection_data;
    XRGAMEPLAY_API void MakeReconnect();
    LevelMapSyncData map_data;
    XRGAMEPLAY_API bool synchronize_map_data();
    XRGAMEPLAY_API bool synchronize_client();
    XRGAMEPLAY_API bool net_start1();
    XRGAMEPLAY_API bool net_start2();
    XRGAMEPLAY_API bool net_start3();
    XRGAMEPLAY_API bool net_start4();
    XRGAMEPLAY_API bool net_start5();
    XRGAMEPLAY_API bool net_start6();
    XRGAMEPLAY_API bool net_start_client1();
    XRGAMEPLAY_API bool net_start_client2();
    XRGAMEPLAY_API bool net_start_client3();
    XRGAMEPLAY_API bool net_start_client4();
    XRGAMEPLAY_API bool net_start_client5();
    XRGAMEPLAY_API bool net_start_client6();
    XRGAMEPLAY_API void net_OnChangeSelfName(NET_Packet* P);
    XRGAMEPLAY_API void CalculateLevelCrc32();

public:
    XRGAMEPLAY_API bool IsChecksumsEqual(u32 check_sum) const;
    // Хост одиночной игры контрольную сумму level.geom не считает (ему не с кем
    // сверяться), а второй клиент через /listen её присылает. Считаем лениво,
    // по первому запросу от сервера.
    XRGAMEPLAY_API void EnsureLevelCrc32();

    // sounds
    xr_vector<ref_sound*> static_Sounds;

    // startup options
    shared_str m_caServerOptions;
    shared_str m_caClientOptions;

    // Starting/Loading
    XRGAMEPLAY_API bool net_Start(const char* op_server, const char* op_client) override;
    XRGAMEPLAY_API void net_Load(const char* name) override;
    XRGAMEPLAY_API void net_Save(const char* name) override;
    XRGAMEPLAY_API void net_Stop() override;
    XRGAMEPLAY_API virtual bool net_Start_client(const char* name);
    XRGAMEPLAY_API void net_Update() override;
    XRGAMEPLAY_API bool Load_GameSpecific_Before() override;
    XRGAMEPLAY_API bool Load_GameSpecific_After() override;
    XRGAMEPLAY_API void Load_GameSpecific_CFORM(CDB::TRI* T, u32 count) override;
    XRGAMEPLAY_API void Load_GameSpecific_CFORM_Serialize(IWriter& writer) override;
    XRGAMEPLAY_API bool Load_GameSpecific_CFORM_Deserialize(IReader& reader) override;
    XRGAMEPLAY_API void Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls) override;

    // Events
    XRGAMEPLAY_API void OnEvent(EVENT E, u64 P1, u64 P2) override;
    XRGAMEPLAY_API void OnFrame(void) override;
    XRGAMEPLAY_API void OnRender() override;
    XRGAMEPLAY_API void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;
    XRGAMEPLAY_API void cl_Process_Event(u16 dest, u16 type, NET_Packet& P);
    XRGAMEPLAY_API void cl_Process_Spawn(NET_Packet& P);
    // budgeted: разбирать очередь спавнов не всю, а по времени-бюджету
    // (sdk_spawn_budget), остальное - следующими кадрами. Ставится только из
    // игрового кадра; все прочие вызовы (загрузка, синхронизация) сливают
    // очередь целиком, как раньше.
    XRGAMEPLAY_API void ProcessGameEvents(bool budgeted = false);
    XRGAMEPLAY_API void ProcessGameSpawns();
    XRGAMEPLAY_API void ProcessCompressedUpdate(NET_Packet& P, const Flags8& compression_type);

    // Input
    XRGAMEPLAY_API void IR_OnKeyboardPress(int key) override;
    XRGAMEPLAY_API void IR_OnKeyboardRelease(int key) override;
    XRGAMEPLAY_API void IR_OnKeyboardHold(int key) override;

    XRGAMEPLAY_API void IR_OnTextInput(pcstr text) override;

    XRGAMEPLAY_API void IR_OnMousePress(int btn) override;
    XRGAMEPLAY_API void IR_OnMouseRelease(int btn) override;
    XRGAMEPLAY_API void IR_OnMouseHold(int btn) override;
    XRGAMEPLAY_API void IR_OnMouseMove(int, int) override;
    XRGAMEPLAY_API void IR_OnMouseWheel(float x, float y) override;

    XRGAMEPLAY_API void IR_OnControllerPress(int key, const ControllerAxisState& state) override;
    XRGAMEPLAY_API void IR_OnControllerRelease(int key, const ControllerAxisState& state) override;
    XRGAMEPLAY_API void IR_OnControllerHold(int key, const ControllerAxisState& state) override;

    XRGAMEPLAY_API void IR_OnControllerAttitudeChange(Fvector change) override;

    XRGAMEPLAY_API void IR_OnActivate() override;
    XRGAMEPLAY_API void IR_OnDeactivate() override;

    // Returns respawn point ID
    XRGAMEPLAY_API int get_RPID(LPCSTR name); // Xottab_DUTY: Seems to be deprecated

    // Game
    XRGAMEPLAY_API void InitializeClientGame(NET_Packet& P);
    XRGAMEPLAY_API void ClientReceive();
    XRGAMEPLAY_API void ClientSend();
    XRGAMEPLAY_API void ClientSendProfileData();
    XRGAMEPLAY_API void ClientSave();
    XRGAMEPLAY_API u32 Objects_net_Save(NET_Packet* _Packet, u32 start, u32 count);
    XRGAMEPLAY_API void Send(NET_Packet& P, u32 dwFlags = 0x0008 /*DPNSEND_GUARANTEED*/, u32 dwTimeout = 0) override;
    XRGAMEPLAY_API void g_cl_Spawn(LPCSTR name, u8 rp, u16 flags, Fvector pos); // only ask server
    XRGAMEPLAY_API void g_sv_Spawn(CSE_Abstract* E); // server reply/command spawning

    // Save/Load/State
    void SLS_Load(LPCSTR name); // Game Load
    XRGAMEPLAY_API void SLS_Default(); // Default/Editor Load
    IC CSpaceRestrictionManager& space_restriction_manager();
    IC CSeniorityHierarchyHolder& seniority_holder();
    IC CClientSpawnManager& client_spawn_manager();
    IC CAutosaveManager& autosave_manager();
#ifdef DEBUG
    IC CDebugRenderer& debug_renderer();
#endif
    XRGAMEPLAY_API void script_gc(); // GC-cycle
    IC CPHCommander& ph_commander();
    IC CPHCommander& ph_commander_scripts();

    XRGAMEPLAY_API CLevel();
    XRGAMEPLAY_API virtual ~CLevel();
    // название текущего уровня
    XRGAMEPLAY_API shared_str name() const override;
    // this method can be used ONLY from CCC_ChangeGameType
    // XXX nitrocaster: why c_str?
    shared_str version() const { return map_data.m_map_version.c_str(); }
    XRGAMEPLAY_API void GetLevelInfo(CServerInfo* si) override;

    // gets the time from the game simulation
    XRGAMEPLAY_API ALife::_TIME_ID GetStartGameTime();
    XRGAMEPLAY_API ALife::_TIME_ID GetGameTime();

    // возвращает время для энвайронмента в милисекундах относительно начала игры
    XRGAMEPLAY_API ALife::_TIME_ID GetEnvironmentGameTime() const override;
    static_assert(std::is_same_v<ALife::_TIME_ID, u64>,
        "Please, change return type of GetEnvironmentGameTime in IGame_Level and CGameLevel accordingly");

    // игровое время в отформатированном виде
    XRGAMEPLAY_API void GetGameDateTime(u32& year, u32& month, u32& day, u32& hours, u32& mins, u32& secs, u32& milisecs);

    XRGAMEPLAY_API float GetGameTimeFactor();
    XRGAMEPLAY_API void SetGameTimeFactor(const float fTimeFactor);
    XRGAMEPLAY_API void SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor);

    XRGAMEPLAY_API float GetEnvironmentTimeFactor() const override;
    XRGAMEPLAY_API void SetEnvironmentTimeFactor(const float fTimeFactor) override;
    XRGAMEPLAY_API void SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor) override;

    // gets current daytime [0..23]
    XRGAMEPLAY_API u8 GetDayTime();
    XRGAMEPLAY_API u32 GetGameDayTimeMS();
    XRGAMEPLAY_API float GetGameDayTimeSec();
    XRGAMEPLAY_API float GetEnvironmentGameDayTimeSec() const override;

protected:
    // CFogOfWarMngr* m_pFogOfWarMngr;
    CMapManager* m_map_manager = nullptr;
    CGameTaskManager* m_game_task_manager = nullptr;

public:
    CMapManager& MapManager() const { return *m_map_manager; }
    CGameTaskManager& GameTaskManager() const { return *m_game_task_manager; }
    XRGAMEPLAY_API void OnAlifeSimulatorLoaded();
    XRGAMEPLAY_API void OnAlifeSimulatorUnLoaded();

protected:
    CBulletManager* m_pBulletManager;

public:
    IC CBulletManager& BulletManager() { return *m_pBulletManager; }
    XRGAMEPLAY_API bool IsServer();
    XRGAMEPLAY_API bool IsClient();
    // Второй игрок одиночной игры (/listen): уровень загружен, но ни сервера,
    // ни A-Life у него нет, все объекты - Remote(). Их логика (Lua-биндеры,
    // схемы, спавн артефактов, симуляция фракций) живёт на хосте; здесь
    // только воспроизведение того, что хост прислал.
    bool IsPuppetClient() const { return !Server && g_pGamePersistent && g_pGamePersistent->GameType() == eGameIDSingle; }
    // NETFLAG_MINIMIZEUPDATES - оптимизация одиночной игры в одном процессе:
    // клиент шлёт серверу обновления раз в секунду, сервер клиенту - тоже. По
    // сети это неприемлемо: второй игрок видел бы мир рывками раз в секунду
    // (интерполяция сталкеров не запускается, а его собственный актёр у хоста
    // стоит). Флаг снимается, как только соединение или клиенты сетевые.
    XRGAMEPLAY_API bool net_MinimizeUpdates() const;
    XRGAMEPLAY_API CSE_Abstract* spawn_item(
        LPCSTR section, const Fvector& position, u32 level_vertex_id, u16 parent_id, bool return_item = false);

protected:
    u32 m_dwCL_PingDeltaSend = 1000;
    u32 m_dwCL_PingLastSendTime = 0;
    u32 m_dwRealPing = 0;

public:
    virtual u32 GetRealPing() { return m_dwRealPing; }
public:
    XRGAMEPLAY_API void remove_objects();
    XRGAMEPLAY_API void OnSessionTerminate(pcstr reason) override;
    file_transfer::client_site* m_file_transfer = nullptr;
    compression::ppmd_trained_stream* m_trained_stream = nullptr;
    compression::lzo_dictionary_buffer m_lzo_dictionary;
    // aligned to 16 bytes m_lzo_working_buffer
    u8* m_lzo_working_memory = nullptr;
    u8* m_lzo_working_buffer = nullptr;
    XRGAMEPLAY_API void init_compression();
    XRGAMEPLAY_API void deinit_compression();
#ifdef DEBUG
    LevelGraphDebugRender* GetLevelGraphDebugRender() const { return levelGraphDebugRender; }
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(); // net1257: узел - в .cpp с script_register (домен)
};

// XXX nitrocaster: should not cast to inherited
IC CLevel& Level() { return *(CLevel*)g_pGameLevel; }
IC game_cl_GameState& Game() { return *Level().game; }
XRGAMEPLAY_API u32 GameID();

#ifdef DEBUG
IC CLevelDebug& DBG() { return *(CLevelDebug*)Level().m_level_debug; }
#endif

IC CSpaceRestrictionManager& CLevel::space_restriction_manager()
{
    VERIFY(m_space_restriction_manager);
    return *m_space_restriction_manager;
}

IC CSeniorityHierarchyHolder& CLevel::seniority_holder()
{
    VERIFY(m_seniority_hierarchy_holder);
    return *m_seniority_hierarchy_holder;
}

IC CClientSpawnManager& CLevel::client_spawn_manager()
{
    VERIFY(m_client_spawn_manager);
    return *m_client_spawn_manager;
}

IC CAutosaveManager& CLevel::autosave_manager()
{
    VERIFY(m_autosave_manager);
    return *m_autosave_manager;
}

#ifdef DEBUG
IC CDebugRenderer& CLevel::debug_renderer()
{
    VERIFY(m_debug_renderer);
    return *m_debug_renderer;
}
#endif

IC CPHCommander& CLevel::ph_commander()
{
    VERIFY(m_ph_commander);
    return *m_ph_commander;
}

IC CPHCommander& CLevel::ph_commander_scripts()
{
    VERIFY(m_ph_commander_scripts);
    return *m_ph_commander_scripts;
}

extern bool g_bDebugEvents;

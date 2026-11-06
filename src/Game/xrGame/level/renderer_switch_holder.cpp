#include "StdAfx.h"
#include "objects/base/player.h" // net1185

#include "renderer_switch_holder.h"

#include "Engine/xrEngine/IGame_Persistent.h"
#include "Engine/xrEngine/IGame_Level.h"
#include "Engine/xrEngine/PS_instance.h"
#include "Engine/xrEngine/Environment.h"
#include "Engine/xrEngine/xr_object.h"
#include "Engine/xrEngine/xr_object_list.h"
#include "Engine/xrEngine/Render.h"

#include "Engine/xrEngine/api/render/RenderVisual.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "Engine/xrEngine/api/render/ParticleCustom.h"

#include "items/hud/player_hud.h"
#include "objects/base/visual_rebind.h"
#include "ai/stalker/stalker_animation_data_storage.h"
#include "objects/base/GameObject.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "inventory/inventory_item.h"
#include "items/hud/HudItem.h"
#include "Level.h"

#include <algorithm>


namespace
{
// Полный перечень живых игровых объектов.
//
// `o_count()` считает только `objects_active` и `objects_sleeping`. Предметы в
// инвентаре NPC там не лежат - замер 8 сентября назвал их поимённо:
// `mil_wpn_ak74`, `mil_wpn_abakan`, `mil_ammo_5.45x39_fmj`. Визуал у них при
// этом есть, и при смене рендера он оставался указателем в память, освобождённую
// вместе с пулом моделей. Отсюда и падение в `CGameObject::Radius()`.
//
// `map_NETID` держит всех сетевых объектов и честно обнуляется в
// `net_Unregister`, так что это единственный полный список. Берём объединение
// всех четырёх источников: активные, спящие, очередь на уничтожение и сетевая
// карта.
void collect_objects(xr_vector<IGameObject*>& out)
{
    out.clear();
    if (!g_pGameLevel)
        return;

    CObjectList& objects = g_pGameLevel->Objects;

    const u32 count = objects.o_count();
    const u32 dying = objects.o_destroy_count();
    out.reserve(count + dying + 512);

    for (u32 i = 0; i < count; ++i)
        if (IGameObject* object = objects.o_get_by_iterator(i))
            out.push_back(object);

    for (u32 i = 0; i < dying; ++i)
        if (IGameObject* object = objects.o_get_destroy_by_iterator(i))
            out.push_back(object);

    for (u32 id = 0; id < 0xffff; ++id)
        if (IGameObject* object = objects.net_Find(u16(id)))
            out.push_back(object);

    // Пятый источник: заготовленные объекты.
    //
    // IGame_ObjectPool::prefetch() создаёт их при загрузке и держит у себя; ни в
    // одном из четырёх списков CObjectList их нет. Визуалы у них при этом есть, и
    // своп оставлял их указывать в пул моделей умершего рендера. Всплывало на
    // выходе из игры: ObjectPool::clear() удаляет объект, тот в деструкторе зовёт
    // cNameVisual_set(), и model_Delete падал на чужом визуале.
    if (g_pGamePersistent)
        for (IGameObject* object : g_pGamePersistent->ObjectPool.prefetched())
            if (object)
                out.push_back(object);

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
}
} // namespace


namespace
{
// Сколько наборов анимаций (motion slots) висит на анимированных визуалах.
//
// Замер под падение `can't find cycle: loophole_2_look_in_0`: анимации умного
// укрытия лежат в отдельных .omf, которые подключаются к скелету при загрузке
// модели. Если после свопа наборов меньше, чем было, - подключились не все, и
// имя действительно не найти. Если столько же - виноват не этот путь.
void count_motion_slots(const xr_vector<IGameObject*>& all, u32& animated, u32& slots)
{
    animated = 0;
    slots = 0;
    for (IGameObject* object : all)
    {
        IRenderVisual* visual = object->GetRenderData().visual;
        if (!visual)
            continue;
        IKinematicsAnimated* skeleton = visual->dcast_PKinematicsAnimated();
        if (!skeleton)
            continue;
        ++animated;
        slots += skeleton->LL_MotionsSlotCount();
    }
}
} // namespace


namespace
{
// Состояние окружения одной строкой.
//
// Небо чёрное и картинка тёмная - а по коду всё восстанавливается: шейдеры
// дескрипторов пересоздаются, lerp() пересчитывает CurrentEnv каждый кадр.
// Значит либо в CurrentEnv нули, либо значения в порядке, а мёртвые текстуры и
// шейдеры на стороне рендера. Эти две ветки и разделяет замер: гадать между
// ними дороже, чем напечатать.
void log_environment(pcstr when)
{
    if (!g_pGamePersistent || !g_pGamePersistent->pEnvironment)
        return;

    CEnvironment& env = g_pGamePersistent->Environment();
    const CEnvDescriptorMixer& e = env.CurrentEnv;

    DiagMsg("~ renderer holders: env %s - sun(%.3f %.3f %.3f) dir(%.2f %.2f %.2f) "
        "amb(%.3f %.3f %.3f) hemi(%.3f %.3f %.3f) sky(%.3f %.3f %.3f) "
        "env(%.3f %.3f %.3f w=%.3f) fog=%.3f far=%.1f cur=%s/%s",
        when,
        e.sun_color.x, e.sun_color.y, e.sun_color.z,
        e.sun_dir.x, e.sun_dir.y, e.sun_dir.z,
        e.ambient.x, e.ambient.y, e.ambient.z,
        e.hemi_color.x, e.hemi_color.y, e.hemi_color.z,
        e.sky_color.x, e.sky_color.y, e.sky_color.z,
        e.env_color.x, e.env_color.y, e.env_color.z, e.env_color.w,
        e.fog_density, e.far_plane,
        env.Current[0] ? "set" : "NULL", env.Current[1] ? "set" : "NULL");

    // Освещённость актора - одно число, отделяющее «мир тёмный, потому что
    // общий свет ноль» от «мир тёмный, потому что запись освещения объекта
    // отдаёт ноль». Смысл имеет строка `before`: она снимается с записи,
    // прожившей до свопа. Строка `after` печатает свежесозданную запись, у
    // которой ещё не было ни одного кадра на обновление, - её надо читать как
    // `before` СЛЕДУЮЩЕГО свопа.
    if (g_pGameLevel)
    {
        if (IsPlayer(Level().CurrentEntity())) // net1185: ROS() есть у любого объекта - класс актёра не нужен
            if (IRender_ObjectSpecific* ros = Level().CurrentEntity()->ROS())
                DiagMsg("~ renderer holders: env %s - actor hemi=%.3f lum=%.3f",
                    when, ros->get_luminocity_hemi(), ros->get_luminocity());
    }
}
} // namespace

void CRendererSwitchHolder::OnRendererDetach()
{
    m_objects.clear();
    m_particles.clear();
    m_had_player_hud = false;

    // 1. Визуалы игровых объектов. Имя - единственное, что переживает своп;
    //    сам указатель умрёт вместе с пулом моделей.
    {
        xr_vector<IGameObject*> all;
        collect_objects(all);
        m_objects.reserve(all.size());

        u32 animated_before = 0, slots_before = 0;
        count_motion_slots(all, animated_before, slots_before);
        DiagMsg("~ renderer holders: before - %u animated visual(s), %u motion slot(s)",
            animated_before, slots_before);

        // Объект с визуалом, но без имени визуала - тот, кого нечем вернуть.
        u32 visual_without_name = 0;

        for (IGameObject* object : all)
        {
            RenderData& data = object->GetRenderData();
            if (!data.visual)
                continue;

            if (!object->cNameVisual().size())
            {
                if (visual_without_name < 10)
                    Msg("! renderer holders: object [%s] section [%s] has a visual but no visual name",
                        object->cName().c_str(), object->cNameSect().c_str());
                ++visual_without_name;
                continue;
            }

            // Обработчик обновления костей живёт в скелете, а не в объекте -
            // единственное, что надо перенести руками. cNameVisual_set() делает
            // ровно это при подмене модели.
            saved_visual saved{ nullptr, nullptr };
            if (IKinematics* kinematics = data.visual->dcast_PKinematics())
            {
                saved.callback = kinematics->GetUpdateCallback();
                saved.callback_param = kinematics->GetUpdateCallbackParam();
            }
            m_objects.emplace(object, saved);

            // Контроллер «движение по анимации» держит И скелет, И CBlend.
            //
            // Игра снимает его сама - CGameObject::OnChangeVisual() не делает
            // ничего другого. Но OnChangeVisual() здесь звать нельзя (см. ниже:
            // у наследников он удаляет физическую оболочку), поэтому ту же
            // работу делаем руками. Без этого контроллер переживает своп с
            // указателем на освобождённый скелет и на CBlend из умершего пула:
            // следующий же NewBlend() ищет свой бленд в новом скелете, не
            // находит и падает в get_animation_root_position по нулевому ключу.
            if (CGameObject* game_object = smart_cast<CGameObject*>(object))
            {
                if (game_object->animation_movement_controlled())
                    game_object->destroy_anim_mov_ctrl();
            }

            // Физическая оболочка держит обратные вызовы В КОСТЯХ скелета.
            // Снять их надо, пока скелет жив: после его смерти ZeroCallbacks()
            // ходит по освобождённой памяти - ровно так падало в
            // CPHShell::ZeroCallbacksRecursive. Сама оболочка при этом цела,
            // элементы хранят номера костей, а не указатели.
            if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
            {
                if (CPhysicsShell* shell = holder->PPhysicsShell())
                    shell->ZeroCallbacks();
            }

            // Напрямую, а не через cNameVisual_set(shared_str()): имя должно
            // остаться, и OnChangeVisual() с пустым визуалом звать нельзя.
            GEnv.Render->model_Delete(data.visual);
        }
        DiagMsg("~ renderer holders: released %u object visual(s) of %u object(s), %u without a name",
            u32(m_objects.size()), u32(all.size()), visual_without_name);

        // 1b. Освещение объекта (IRender_ObjectSpecific, он же CROS_impl).
        //
        // Это не «дополнительные данные объекта», как читается по имени, а
        // ЕДИНСТВЕННЫЙ источник hemi и sun для всего, что светится не по
        // лайтмапе: деревьев, травы, NPC, ящиков. CRender::apply_object() берёт
        // оттуда o_hemi/o_sun/o_hemi_cube на каждый видимый объект.
        //
        // Создаёт его рендер (ros_create), а внутри лежит список
        // xr_vector<Item> с указателями на `light` из светобазы рендера. База
        // умирает вместе со старой реализацией - и указатели повисают. Падения
        // при этом нет: значения просто становятся мусором, чаще всего нулевым,
        // и сцена уходит в темноту при совершенно правильном небе и работающем
        // солнце. Ровно эта картинка и была: бетон с лайтмапой освещён, трава и
        // деревья - чёрные силуэты.
        //
        // Возвращать нечего: renderable_ROS() создаёт объект заново по первому
        // обращению уже на новом рендере. Достаточно снять.
        {
            u32 released = 0;
            for (IGameObject* object : all)
            {
                RenderData& data = object->GetRenderData();
                if (!data.pROS)
                    continue;
                GEnv.Render->ros_destroy(data.pROS);
                ++released;
            }
            DiagMsg("~ renderer holders: released %u object lighting record(s)", released);
        }
    }

    // 1a. Кэш таблиц анимаций сталкеров. Он ключуется указателем на скелет - и
    //     при поиске РАЗЫМЕНОВЫВАЕТ сохранённый указатель (data_predicate зовёт
    //     object.first->LL_MotionsSlotCount()). После свопа все скелеты
    //     освобождены вместе с пулом моделей, так что первый же поиск идёт по
    //     мёртвой памяти, а совпавший по случайности адрес отдаёт таблицу от
    //     ЧУЖОГО скелета: отсюда «There is no animation idle_2_idle_3» в логе и
    //     падение в shared_motions::motion_def() на пустом контейнере.
    //
    //     Игра чистит его на каждом старте уровня (Level_network.cpp); смена
    //     рендера - тот же случай.
    stalker_animation_data_storage().clear();
    DiagMsg("~ renderer holders: stalker animation data storage cleared");

    // 2. Партиклы. Имя эффекта знает сам визуал, поэтому его надо снять до
    //    удаления. Состояние проигрывания восстановим - иначе зацикленные
    //    эффекты (аномалии, костры) молча погаснут.
    if (g_pGamePersistent)
    {
        m_particles.reserve(g_pGamePersistent->ps_active.size());
        for (CPS_Instance* instance : g_pGamePersistent->ps_active)
        {
            if (!instance)
                continue;

            IRenderable* renderable = instance->dcast_Renderable();
            if (!renderable)
                continue;

            RenderData& data = renderable->GetRenderData();
            if (!data.visual)
                continue;

            IParticleCustom* particles = data.visual->dcast_ParticleCustom();
            const shared_str name = particles ? particles->Name() : shared_str();
            const bool playing = particles && particles->IsPlaying();
            const bool hud = particles && particles->GetHudMode();

            // Матрицу спрашиваем У ВИЗУАЛА, а не берём renderable.xform.
            // play_at_pos() - тот путь, которым ставятся аномалии, костры и
            // прочая статика уровня, - отдаёт место эффекта прямо в
            // UpdateParent() и renderable.xform не трогает: у объекта там
            // остаётся единичная матрица. Первый заход я взял её - и весь
            // уровень партиклов собрался в начале координат.
            Fmatrix parent;
            parent.identity();
            BOOL parent_xform = FALSE;
            if (particles)
                particles->GetParent(parent, parent_xform);

            m_particles.push_back({ instance, name, parent, parent_xform, playing, hud });

            GEnv.Render->model_Delete(data.visual);
            data.visual = nullptr;
        }
        DiagMsg("~ renderer holders: released %u particle visual(s)", u32(m_particles.size()));
    }

    // 3. HUD игрока. Уровень создаёт и удаляет его целиком, здесь то же самое.
    //    Предметы сначала узнают об откреплении, иначе их конечный автомат
    //    останется думать, что он на руках.
    if (g_player_hud)
    {
        // Проигрываемая анимация HUD-предмета - это `const CMotionDef*` из
        // модели, которая живёт в пуле player_hud. Пул умрёт вместе с ним, и
        // указатель повиснет: CHudItem::UpdateCL продолжит читать `marks`
        // мёртвого определения - падение в motion_marks::pick_mark.
        //
        // Останавливаем анимацию без обратного вызова: конечный автомат предмета
        // не должен получить «анимация доиграла», её просто больше нет.
        u32 stopped = 0;
        {
            xr_vector<IGameObject*> all;
            collect_objects(all);
            for (IGameObject* object : all)
            {
                CInventoryItem* item = object->cast_inventory_item();
                CHudItem* hud_item = item ? item->cast_hud_item() : nullptr;
                if (!hud_item)
                    continue;
                hud_item->StopCurrentAnimWithoutCallback();
                ++stopped;
            }
        }

        g_player_hud->detach_item_idx(1);
        g_player_hud->detach_item_idx(0);
        xr_delete(g_player_hud);
        m_had_player_hud = true;
        DiagMsg("~ renderer holders: player hud released, %u hud animation(s) stopped", stopped);
    }

    // 4. Окружение: небо, облака, дождь, молнии, блики. Пара уже написана и
    //    используется при смене устройства - здесь ровно тот же случай.
    if (g_pGamePersistent && g_pGamePersistent->pEnvironment)
    {
        log_environment("before");
        g_pGamePersistent->Environment().OnDeviceDestroy();
        DiagMsg("~ renderer holders: environment released");
    }
}

void CRendererSwitchHolder::OnRendererAttach()
{
    if (g_pGamePersistent && g_pGamePersistent->pEnvironment)
    {
        g_pGamePersistent->Environment().OnDeviceCreate();
        log_environment("after ");
        DiagMsg("~ renderer holders: environment restored");
    }

    if (m_had_player_hud)
    {
        g_player_hud = xr_new<player_hud>();
        g_player_hud->load_default();
        m_had_player_hud = false;
        DiagMsg("~ renderer holders: player hud restored");
    }

    u32 particles = 0;
    for (const saved_particle& saved : m_particles)
    {
        if (!saved.instance || !saved.name.size())
            continue;

        IRenderable* renderable = saved.instance->dcast_Renderable();
        if (!renderable)
            continue;

        RenderData& data = renderable->GetRenderData();
        data.visual = GEnv.Render->model_CreateParticles(saved.name.c_str());
        if (!data.visual)
            continue;

        if (IParticleCustom* custom = data.visual->dcast_ParticleCustom())
        {
            // Родительская матрица живёт ВНУТРИ визуала: новый визуал рождается
            // с единичной, и эффект оказывается в начале координат. Возвращаем
            // ровно то, что сняли с прежнего визуала, и тем же способом
            // (bXFORM), которым его туда положили - порядком как в play_at_pos:
            // сначала матрица, потом Play().
            const Fvector zero_velocity{ 0.f, 0.f, 0.f };
            custom->UpdateParent(saved.parent, zero_velocity, saved.parent_xform);

            custom->SetHudMode(saved.hud);
            if (saved.playing)
                custom->Play();
        }
        ++particles;
    }
    DiagMsg("~ renderer holders: restored %u particle visual(s)", particles);
    m_particles.clear();

    // Обход ТЕКУЩЕГО списка, а не сохранённого: за время свопа объект мог быть
    // уничтожен, и вызов по сохранённому указателю был бы обращением к
    // освобождённой памяти.
    u32 visuals = 0;
    u32 spawned = 0;
    u32 orphans = 0;
    {
        xr_vector<IGameObject*> all;
        collect_objects(all);

        for (IGameObject* object : all)
        {
            RenderData& data = object->GetRenderData();

            if (data.visual)
            {
                // Визуал у объекта уже есть: либо он появился за время свопа и
                // создал его сам на новом рендере, либо мы его и не снимали.
                //
                // Раньше здесь стоял простой continue - и этого было мало. Если
                // объект есть в m_objects, значит визуал ему снимали МЫ, а
                // теперь у него другой; его физическая оболочка всё ещё смотрит
                // на снятый скелет. Указатель не падает, он отдаёт мусор, и
                // зверь, поднимаясь по костям такой оболочки, уходит в цикл без
                // выхода. Поэтому перенацеливаем оболочку и здесь.
                ++spawned;

                const auto it = m_objects.find(object);
                if (it != m_objects.end())
                {
                    if (IKinematics* kinematics = data.visual->dcast_PKinematics())
                    {
                        kinematics->SetUpdateCallback(it->second.callback);
                        kinematics->SetUpdateCallbackParam(it->second.callback_param);

                        if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
                            if (CPhysicsShell* shell = holder->PPhysicsShell())
                            {
                                shell->SetKinematics(kinematics);
                                shell->SetCallbacks();
                            }
                    }
                    m_objects.erase(it);
                }
                continue;
            }

            const shared_str name = object->cNameVisual();
            if (!name.size())
                continue; // визуала у него не было и нет

            data.visual = GEnv.Render->model_Create(name.c_str());
            if (!data.visual)
            {
                ++orphans;
                continue;
            }

            const auto it = m_objects.find(object);
            if (it != m_objects.end())
            {
                if (IKinematics* kinematics = data.visual->dcast_PKinematics())
                {
                    kinematics->SetUpdateCallback(it->second.callback);
                    kinematics->SetUpdateCallbackParam(it->second.callback_param);
                }
                m_objects.erase(it);
            }

            // Оболочку перенацеливаем ДО всего остального: дальше по коду
            // (in_ChangeVisual) её могут деактивировать, а деактивация ходит по
            // костям через PKinematics(). Пока он указывает на мёртвый скелет,
            // любой такой вызов - обращение к освобождённой памяти.
            if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
            {
                if (CPhysicsShell* shell = holder->PPhysicsShell())
                {
                    if (IKinematics* kinematics = data.visual->dcast_PKinematics())
                    {
                        shell->SetKinematics(kinematics);
                        shell->SetCallbacks();
                    }
                }
            }

            // OnChangeVisual() здесь звать НЕЛЬЗЯ, хотя название обещает
            // обратное. Это не «визуал изменился», а «визуал сняли»:
            // CDestroyablePhysicsObject::OnChangeVisual безусловно удаляет
            // физическую оболочку и рядом стоит VERIFY(0 == Visual()) - то есть
            // автор писал его только под снятие модели. Вызов с действительным
            // визуалом оставлял ящики и бочки без оболочки, и они падали в
            // CPhysicObject::UpdateCL по нулевому m_pPhysicsShell.
            //
            // Всё, что нужно на самом деле, делает rebind_after_visual_change:
            // менеджер анимаций сталкера, физподдержка персонажа и матрицы
            // костей. Не переносится только сброс кэша площадей костей в
            // CEntityAlive - он пересчитается лениво и на падение не влияет.
            rebind_after_visual_change(smart_cast<CGameObject*>(object));

            ++visuals;
        }
    }

    DiagMsg("~ renderer holders: restored %u object visual(s), %u kept their own, "
        "%u gone before the restore", visuals, spawned, u32(m_objects.size()));

    {
        xr_vector<IGameObject*> all;
        collect_objects(all);
        u32 animated_after = 0, slots_after = 0;
        count_motion_slots(all, animated_after, slots_after);
        DiagMsg("~ renderer holders: after  - %u animated visual(s), %u motion slot(s)",
            animated_after, slots_after);
    }

    if (orphans)
        Msg("! renderer holders: %u object(s) could not get a visual back", orphans);

    // Режим трассировки освещения актора.
    //
    // Единственное, что игра когда-либо настраивает в записи освещения, -
    // CActor::net_Spawn ставит TRACE_ALL. Запись мы сняли, новая рождается со
    // значением по умолчанию, а геттера у режима нет - вернуть можно только
    // повторив вызов. От него зависит `bIndoor` в CGamePersistent и показания
    // детекторов.
    if (g_pGameLevel)
    {
        if (IsPlayer(Level().CurrentEntity())) // net1185: ROS() есть у любого объекта - класс актёра не нужен
            if (IRender_ObjectSpecific* ros = Level().CurrentEntity()->ROS())
            {
                ros->force_mode(IRender_ObjectSpecific::TRACE_ALL);
                DiagMsg("~ renderer holders: actor lighting mode restored");
            }
    }

    // Сверка оболочек со скелетами.
    //
    // Оболочка и визуал - две разные сущности, и связывает их только указатель
    // CPhysicsShell::m_pKinematics, который своп обязан перенацелить. Если хоть
    // одна оболочка осталась смотреть на скелет из мёртвого пула моделей,
    // падения не будет: указатель ещё «читается». Читается мусор. Дальше в
    // CPHShell::NearestToPoint() зверь берёт номер кости у элемента оболочки и
    // поднимается по родителям к корню - по чужой памяти, где корня нет. Цикл
    // без ограничителя, кадр не кончается, движок висит намертво (ровно так и
    // повисло после ESC: стек показал CStateGroupDrag<CAI_Dog> ->
    // phcapture_create -> NearestToPoint).
    //
    // Проверка - сравнение двух указателей на объект, зато называет виноватого
    // по имени вместо зависания без следа.
    {
        xr_vector<IGameObject*> all;
        collect_objects(all);

        u32 mismatched = 0;
        for (IGameObject* object : all)
        {
            CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
            if (!holder)
                continue;

            CPhysicsShell* shell = holder->PPhysicsShell();
            if (!shell)
                continue;

            IRenderVisual* visual = object->GetRenderData().visual;
            IKinematics* actual = visual ? visual->dcast_PKinematics() : nullptr;
            if (shell->PKinematics() == actual)
                continue;

            if (mismatched < 10)
                Msg("! renderer holders: object [%s] visual [%s] - physics shell still points at "
                    "another skeleton (shell %p, visual %p)",
                    object->cName().c_str(), object->cNameVisual().c_str(),
                    (void*)shell->PKinematics(), (void*)actual);
            ++mismatched;
        }

        if (mismatched)
            Msg("! renderer holders: %u physics shell(s) out of sync with their skeleton", mismatched);
        else
            DiagMsg("~ renderer holders: every physics shell matches its skeleton");
    }

    m_objects.clear();
}

// net1435 (пакет 3): файловая система xrCore - CLocatorAPI на временной папке.
//
// Через неё идёт всё чтение игры: псевдонимы путей ($game_data$ и др.) из fsgame.ltx, перечень файлов, чтение,
// запись, #include в ltx. Тест собирает во временной папке маленькую «игру» (fsgame.ltx, gamedata, appdata),
// поднимает на ней настоящий CLocatorAPI и после каждого кейса убирает и его, и папку. Остальные тесты xrTests
// файловую систему не видят: вне кейсов этого файла xr_FS пуст, как и раньше.
//
// Только Windows: пути в тесте записаны с обратной косой чертой, а регистр имён приводится к нижнему.
#include "tests.h"

#include "Core/xrCore/XML/XMLDocument.hpp"
#include "Core/xrCore/cdb/xrCDB.h"

#if defined(XR_PLATFORM_WINDOWS)

#    include <cstring>
#    include <filesystem>
#    include <fstream>
#    include <string>
#    include <system_error>
#    include <vector>
#    include <xmmintrin.h>

namespace
{
namespace stdfs = std::filesystem;

void write_file(const stdfs::path& path, const std::string& bytes)
{
    std::ofstream file(path, std::ios::binary);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

const std::string ak_text = "[wpn_ak]\r\ncost = 1500\r\n";

std::string big_bytes()
{
    // больше 16 КБ: такие файлы CLocatorAPI читает отображением в память, а не чтением в буфер
    std::string bytes(40000, '\0');
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = static_cast<char>('a' + i % 26);
    return bytes;
}

struct fs_sandbox
{
    stdfs::path root;
    char params[16];
    char* saved_params = nullptr;
    bool own_efs = false;

    fs_sandbox()
    {
        REQUIRE((xr_FS.get() == nullptr));

        std::error_code ignored;
        root = stdfs::temp_directory_path() / "xrtests_core_fs";
        stdfs::remove_all(root, ignored);
        stdfs::create_directories(root / "gamedata" / "configs" / "weapons");
        stdfs::create_directories(root / "gamedata" / "textures");
        stdfs::create_directories(root / "appdata" / "xml");
        stdfs::create_directories(root / "appdata" / "ui");

        // формат строки: псевдоним = рекурсивно | следить | корень | добавка
        write_file(root / "fsgame.ltx",
            "; test file system\r\n"
            "$app_data_root$ = true | false | $fs_root$ | appdata\\\r\n"
            "$game_data$ = true | true | $fs_root$ | gamedata\\\r\n"
            "$game_config$ = true | false | $game_data$ | configs\\\r\n"
            "$logs$ = true | false | $app_data_root$ | logs\\\r\n");
        write_file(root / "gamedata" / "configs" / "system.ltx",
            "#include \"weapons\\ak.ltx\"\r\n"
            "#include \"mod_*.ltx\"\r\n"
            "[system]\r\n"
            "name = base\r\n");
        write_file(root / "gamedata" / "configs" / "weapons" / "ak.ltx", ak_text);
        write_file(root / "gamedata" / "configs" / "mod_a.ltx", "[mod_a]\r\nv = 1\r\n");
        write_file(root / "gamedata" / "configs" / "mod_b.ltx", "[mod_b]:mod_a\r\nw = 2\r\n");
        write_file(root / "gamedata" / "textures" / "big.bin", big_bytes());
        // XML лежит в appdata, чтобы не менять счёт файлов gamedata в кейсах про перечни
        write_file(root / "appdata" / "xml" / "main.xml",
            "<root>\r\n"
            "#include \"xml\\part.xml\"\r\n"
            "  #include \"ui\\icons.xml\"\r\n"
            "<tail>3</tail>\r\n"
            "</root>\r\n");
        write_file(root / "appdata" / "xml" / "part.xml", "<part>1</part>\r\n");
        write_file(root / "appdata" / "ui" / "icons.xml", "<icon>2</icon>\r\n");
        write_file(root / "appdata" / "xml" / "bad.xml", "<root>\r\n#include \"xml\\nothing.xml\"\r\n</root>\r\n");

        // Core в тестах не инициализирован: строка параметров пуста, а файловая система её читает. «-nolog» - чтобы
        // журнал не открывал файл во временной папке.
        xr_strcpy(params, "-nolog");
        saved_params = Core.Params;
        Core.Params = params;

        xr_FS = xr_make_unique<CLocatorAPI>();
        if (!xr_EFS)
        {
            xr_EFS = xr_make_unique<EFS_Utils>();
            own_efs = true;
        }
        FS._initialize(0, nullptr, (root / "fsgame.ltx").string().c_str());
    }

    ~fs_sandbox()
    {
        FS._destroy();
        xr_FS = nullptr;
        if (own_efs)
            xr_EFS = nullptr;
        Core.Params = saved_params;

        std::error_code ignored;
        stdfs::remove_all(root, ignored);
    }

    // Полный путь так, как его строит сама файловая система (нижний регистр, обратная косая черта).
    static std::string full(pcstr alias, pcstr name)
    {
        string_path path;
        FS.update_path(path, alias, name);
        return path;
    }

    static bool on_disk(const std::string& path)
    {
        return stdfs::exists(stdfs::path(path));
    }
};
} // namespace

TEST_SUITE("core_fs")
{
    TEST_CASE("path helpers that need no file system")
    {
        CHECK(EFS_Utils::ExtractFileName("c:\\dir\\file.ext") == "file");
        CHECK(EFS_Utils::ExtractFileExt("c:\\dir\\file.ext") == ".ext");
        CHECK(EFS_Utils::ExtractFilePath("c:\\dir\\file.ext") == "c:\\dir\\");
        CHECK(EFS_Utils::ExtractFileExt("c:\\dir\\noext") == "");
        CHECK(EFS_Utils::ExcludeBasePath("c:\\game\\gamedata\\x.ltx", "gamedata\\") == "x.ltx");
        CHECK(EFS_Utils::ExcludeBasePath("c:\\game\\x.ltx", "gamedata\\") == "c:\\game\\x.ltx"); // нет основы - как есть

        EFS_Utils utils;
        CHECK(utils.ChangeFileExt("a\\b.txt", ".bak") == "a\\b.bak");
        CHECK(utils.ChangeFileExt("a\\b", ".bak") == "a\\b.bak");
        CHECK(utils.ChangeFileExt("a\\b.txt", "") == "a\\b");

        CHECK(PatternMatch("abc.ltx", "*.ltx"));
        CHECK(PatternMatch("abc.ltx", "a?c.*"));
        CHECK(PatternMatch("abc", "abc"));
        CHECK(PatternMatch("abc", "*b*"));
        CHECK(PatternMatch("", "*"));
        CHECK(PatternMatch("configs\\weapons\\ak.ltx", "*.ltx")); // звёздочка проходит и через разделители
        CHECK_FALSE(PatternMatch("abc.ltx", "*.xml"));
        CHECK_FALSE(PatternMatch("abc", "ab"));
        CHECK_FALSE(PatternMatch("abc", "a*d"));
        CHECK_FALSE(PatternMatch("ABC", "abc")); // регистр учитывается
    }

    TEST_CASE("FS_Path joins root and addition, lowercases, keeps the trailing separator")
    {
        FS_Path path("C:\\Root\\", "Sub", ".EXT", nullptr, 0);
        CHECK(std::string(path.m_Path) == "c:\\root\\sub\\");
        CHECK(std::string(path.m_Root) == "c:\\root\\");
        CHECK(std::string(path.m_Add) == "sub");
        CHECK(std::string(path.m_DefExt) == ".ext");

        string_path dest;
        CHECK(std::string(path._update(dest, "Dir\\File.TXT")) == "c:\\root\\sub\\dir\\file.txt");
        CHECK(std::string(path._update(dest, "")) == "c:\\root\\sub\\");

        path._set("Other\\");
        CHECK(std::string(path.m_Path) == "c:\\root\\other\\");
        path._set_root("D:\\X");
        CHECK(std::string(path.m_Root) == "d:\\x\\");
        CHECK(std::string(path.m_Path) == "d:\\x\\other\\");
    }

    TEST_CASE_FIXTURE(fs_sandbox, "aliases from fsgame.ltx resolve to full paths")
    {
        REQUIRE(FS.path_exist("$fs_root$"));
        CHECK(FS.path_exist("$app_data_root$"));
        CHECK(FS.path_exist("$game_data$"));
        CHECK(FS.path_exist("$game_config$"));
        CHECK_FALSE(FS.path_exist("$no_such_alias$"));

        const std::string fs_root = FS.get_path("$fs_root$")->m_Path;
        REQUIRE_FALSE(fs_root.empty());
        CHECK(fs_root.back() == '\\');

        // псевдоним, заданный через другой псевдоним, раскрывается до конца; имя приводится к нижнему регистру
        CHECK(full("$game_data$", "") == fs_root + "gamedata\\");
        CHECK(full("$game_config$", "System.LTX") == fs_root + "gamedata\\configs\\system.ltx");
        CHECK(full("$logs$", "x.log") == fs_root + "appdata\\logs\\x.log");

        // флаги строки: «рекурсивно» и «следить»
        CHECK(FS.get_path("$game_data$")->m_Flags.is(FS_Path::flRecurse));
        CHECK(FS.get_path("$game_data$")->m_Flags.is(FS_Path::flNotif));
        CHECK_FALSE(FS.get_path("$app_data_root$")->m_Flags.is(FS_Path::flNotif));

        // неизвестный псевдоним: по требованию - nullptr вместо аварии
        string_path dest;
        CHECK(FS.update_path(dest, "$no_such_alias$", "x", false) == nullptr);
        FS_Path* found = nullptr;
        CHECK_FALSE(FS.get_path("$no_such_alias$", &found));
        CHECK(FS.get_path("$game_data$", &found));
        CHECK(found == FS.get_path("$game_data$"));
    }

    TEST_CASE_FIXTURE(fs_sandbox, "files found at start are visible and readable, small and large")
    {
        CHECK(FS.exist("$game_config$", "system.ltx"));
        CHECK(FS.exist("$game_config$", "SYSTEM.LTX")); // регистр имени не важен
        CHECK(FS.exist("$game_config$", "weapons\\ak.ltx"));
        CHECK_FALSE(FS.exist("$game_config$", "missing.ltx"));

        const std::string ak = full("$game_config$", "weapons\\ak.ltx");
        CHECK(FS.file_length(ak.c_str()) == static_cast<int>(ak_text.size()));
        CHECK(FS.get_file_age(ak.c_str()) != u32(-1));
        CHECK(FS.file_length(full("$game_config$", "missing.ltx").c_str()) == -1);
        CHECK(FS.get_file_age(full("$game_config$", "missing.ltx").c_str()) == u32(-1));

        IReader* small_file = FS.r_open("$game_config$", "weapons\\ak.ltx");
        REQUIRE(small_file != nullptr);
        CHECK(small_file->length() == ak_text.size());
        CHECK(std::string(static_cast<const char*>(small_file->pointer()), small_file->length()) == ak_text);
        FS.r_close(small_file);
        CHECK(small_file == nullptr);

        const std::string expected = big_bytes();
        IReader* big_file = FS.r_open("$game_data$", "textures\\big.bin");
        REQUIRE(big_file != nullptr);
        REQUIRE(big_file->length() == expected.size());
        CHECK(std::string(static_cast<const char*>(big_file->pointer()), big_file->length()) == expected);
        FS.r_close(big_file);

        // чтение по полному пути, без псевдонима
        IReader* by_full_path = FS.r_open(ak.c_str());
        REQUIRE(by_full_path != nullptr);
        FS.r_close(by_full_path);

        CHECK(FS.r_open("$game_config$", "missing.ltx") == nullptr);
    }

    TEST_CASE_FIXTURE(fs_sandbox, "file lists: recursion, masks, folders, clamped extensions")
    {
        FS_FileSet files;
        CHECK(FS.file_list(files, "$game_data$", FS_ListFiles) == 5);
        CHECK(files.count(FS_File("configs\\system.ltx")) == 1); // имена - относительно папки, с подпапками
        CHECK(files.count(FS_File("configs\\weapons\\ak.ltx")) == 1);
        CHECK(files.count(FS_File("textures\\big.bin")) == 1);

        files.clear();
        CHECK(FS.file_list(files, "$game_data$", FS_ListFiles, "*.ltx") == 4);
        CHECK(files.count(FS_File("textures\\big.bin")) == 0);

        files.clear();
        CHECK(FS.file_list(files, "$game_config$", FS_ListFiles | FS_RootOnly) == 3); // без подпапок
        CHECK(files.count(FS_File("weapons\\ak.ltx")) == 0);

        files.clear();
        CHECK(FS.file_list(files, "$game_config$", FS_ListFiles | FS_RootOnly | FS_ClampExt) == 3);
        CHECK(files.count(FS_File("system")) == 1);
        CHECK(files.count(FS_File("mod_a")) == 1);

        files.clear();
        CHECK(FS.file_list(files, "$game_data$", FS_ListFolders) == 3);
        CHECK(files.count(FS_File("configs\\weapons\\")) == 1); // папки - с разделителем на конце
        files.clear();
        CHECK(FS.file_list(files, "$game_data$", FS_ListFolders | FS_RootOnly) == 2);
        CHECK(files.count(FS_File("configs\\")) == 1);
        CHECK(files.count(FS_File("textures\\")) == 1);

        // папки, которой нет, в перечне нет: пустой результат, не авария
        files.clear();
        CHECK(FS.file_list(files, full("$game_data$", "nothing\\").c_str(), FS_ListFiles) == 0);

        // тот же перечень строками
        xr_vector<pstr>* names = FS.file_list_open("$game_data$", "configs\\", FS_ListFiles | FS_RootOnly);
        REQUIRE(names != nullptr);
        REQUIRE(names->size() == 3);
        CHECK(std::string((*names)[0]) == "mod_a.ltx"); // по алфавиту
        CHECK(std::string((*names)[1]) == "mod_b.ltx");
        CHECK(std::string((*names)[2]) == "system.ltx");
        FS.file_list_close(names);
        CHECK(names == nullptr);
        CHECK(FS.file_list_open("$game_data$", "nothing\\", FS_ListFiles) == nullptr);
    }

    TEST_CASE_FIXTURE(fs_sandbox, "ini from disk follows #include, by name and by mask")
    {
        CInifile ini(full("$game_config$", "system.ltx").c_str());

        CHECK(ini.section_count() == 4);
        CHECK(ini.section_exist("system"));
        CHECK(ini.r_u32("wpn_ak", "cost") == 1500); // #include "weapons\ak.ltx"
        CHECK(ini.section_exist("mod_a"));          // #include "mod_*.ltx": оба файла, по алфавиту
        CHECK(ini.r_u32("mod_b", "w") == 2);
        CHECK(ini.r_u32("mod_b", "v") == 1); // mod_b наследует mod_a из соседнего включённого файла
    }

    TEST_CASE_FIXTURE(fs_sandbox, "xml from disk follows #include lines")
    {
        XMLDocument xml;
        REQUIRE(xml.Load("$app_data_root$", "xml\\main.xml", false));
        // имя включаемого файла - от того же псевдонима, что и у главного, а не от папки главного файла
        CHECK(xml.ReadInt("part", 0, -1) == 1);
        CHECK(xml.ReadInt("icon", 0, -1) == 2); // путь, начинающийся с «ui», идёт через папку интерфейса
        CHECK(xml.ReadInt("tail", 0, -1) == 3); // текст после включений на месте

        // нет включаемого файла или самого файла: по требованию - отказ, а не авария
        XMLDocument bad;
        CHECK_FALSE(bad.Load("$app_data_root$", "xml\\bad.xml", false));
        XMLDocument absent;
        CHECK_FALSE(absent.Load("$app_data_root$", "xml\\absent.xml", false));

        // повторная загрузка в тот же объект заменяет документ (net1435: раньше оставался первый)
        REQUIRE(xml.Load("$app_data_root$", "xml\\part.xml", false));
        CHECK(std::string(xml.GetRoot()->Value()) == "part");
    }

    TEST_CASE_FIXTURE(fs_sandbox, "collision model survives its cache file; a changed source or damaged file is refused")
    {
        // та же сцена, что в test_core_cdb.cpp: пол (y = 0) и полка (y = 5), по два треугольника
        const float corners[4][2] = {
            {  0.f,  0.f },
            {  0.f, 10.f },
            { 10.f, 10.f },
            { 10.f,  0.f }
        }; // x, z
        std::vector<Fvector> verts;
        for (float y : { 0.f, 5.f })
        {
            for (const auto& corner : corners)
            {
                Fvector v;
                v.set(corner[0], y, corner[1]);
                verts.push_back(v);
            }
        }
        std::vector<CDB::TRI> tris(4);
        const u32 indices[4][3] = {
            { 0, 1, 2 },
            { 0, 2, 3 },
            { 4, 5, 6 },
            { 4, 6, 7 }
        };
        for (u32 i = 0; i < 4; ++i)
        {
            tris[i] = CDB::TRI{};
            for (u32 k = 0; k < 3; ++k)
                tris[i].verts[k] = indices[i][k];
            tris[i].material = i < 2 ? 1 : 2;
        }

        CDB::MODEL model;
        const unsigned saved_csr = _mm_getcsr(); // build() меняет режим денормализованных чисел потока
        model.build(verts.data(), static_cast<u32>(verts.size()), tris.data(), static_cast<u32>(tris.size()));
        _mm_setcsr(saved_csr);
        model.set_model_crc32(0x1234); // сумма исходного файла уровня: по ней кеш признаётся устаревшим

        const std::string cache = full("$app_data_root$", "cache\\level.cform_cache");
        REQUIRE(model.serialize(cache.c_str()));
        CHECK(FS.exist(cache.c_str()));

        CDB::MODEL loaded;
        loaded.set_model_crc32(0x1234);
        REQUIRE(loaded.deserialize(cache.c_str()));
        REQUIRE(loaded.get_verts_count() == 8);
        REQUIRE(loaded.get_tris_count() == 4);
        CHECK(std::memcmp(loaded.get_verts(), verts.data(), 8 * sizeof(Fvector)) == 0);
        CHECK(std::memcmp(loaded.get_tris(), tris.data(), 4 * sizeof(CDB::TRI)) == 0);

        // загруженная модель отвечает на запросы так же, как собранная
        Fvector start, down;
        start.set(2, 10, 5);
        down.set(0, -1, 0);
        CDB::COLLIDER collider;
        collider.ray_query(CDB::OPT_ONLYNEAREST, &loaded, start, down, 100.f);
        REQUIRE(collider.r_count() == 1);
        CHECK(collider.r_begin()->id == 2);
        CHECK(collider.r_begin()->range == doctest::Approx(5.f));

        CDB::MODEL changed_source;
        changed_source.set_model_crc32(0x9999);
        CHECK_FALSE(changed_source.deserialize(cache.c_str()));

        CDB::MODEL no_file;
        no_file.set_model_crc32(0x1234);
        CHECK_FALSE(no_file.deserialize(full("$app_data_root$", "cache\\absent").c_str()));

        // один испорченный байт в вершинах: файл: [сумма источника][сумма модели][вершин][треугольников][вершины]...
        std::ifstream in(stdfs::path(cache), std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        REQUIRE(bytes.size() > 16 + 8 * sizeof(Fvector));
        bytes[20] = static_cast<char>(bytes[20] ^ 0x40);
        const std::string damaged = full("$app_data_root$", "cache\\damaged.cform_cache");
        write_file(stdfs::path(damaged), bytes);

        CDB::MODEL from_damaged;
        from_damaged.set_model_crc32(0x1234);
        CHECK_FALSE(from_damaged.deserialize(damaged.c_str()));
        CHECK(from_damaged.get_verts_count() == 8); // как есть: счётчики читаются до проверки и остаются от отказа
        CHECK(from_damaged.get_verts() == nullptr); // а самих вершин нет
    }

    TEST_CASE_FIXTURE(fs_sandbox, "write, copy, rename and delete keep the file list and the disk in step")
    {
        const std::string slot = full("$app_data_root$", "saves\\slot1.sav");
        const std::string copy = full("$app_data_root$", "saves\\copy.sav");
        const std::string moved = full("$app_data_root$", "saves\\moved.sav");
        CHECK_FALSE(FS.exist(slot.c_str()));

        // запись создаёт недостающие папки; имя приводится к нижнему регистру
        IWriter* writer = FS.w_open("$app_data_root$", "Saves\\Slot1.SAV");
        REQUIRE(writer != nullptr);
        writer->w_u32(0xABCD1234);
        writer->w_stringZ("payload");
        FS.w_close(writer);
        CHECK(writer == nullptr);

        CHECK(FS.exist(slot.c_str())); // записанный файл сразу в перечне
        CHECK(on_disk(slot));
        CHECK(FS.file_length(slot.c_str()) == 12);
        IReader* reader = FS.r_open(slot.c_str());
        REQUIRE(reader != nullptr);
        CHECK(reader->r_u32() == 0xABCD1234);
        FS.r_close(reader);

        FS.file_copy(slot.c_str(), copy.c_str());
        CHECK(FS.exist(copy.c_str()));
        CHECK(FS.file_length(copy.c_str()) == 12);
        CHECK(FS.exist(slot.c_str()));

        FS.file_rename(copy.c_str(), moved.c_str());
        CHECK(FS.exist(moved.c_str()));
        CHECK(on_disk(moved));
        CHECK_FALSE(FS.exist(copy.c_str()));
        CHECK_FALSE(on_disk(copy));

        // без права перезаписи существующая цель остаётся, источник тоже
        FS.file_rename(slot.c_str(), moved.c_str(), false);
        CHECK(FS.exist(slot.c_str()));
        CHECK(on_disk(slot));

        FS.file_delete(moved.c_str());
        CHECK_FALSE(FS.exist(moved.c_str()));
        CHECK_FALSE(on_disk(moved));
        FS.file_delete(moved.c_str()); // повторное удаление - ничего не происходит

        // net1435: файл в новой папке глубиной в два уровня виден в перечне и по верхней папке. Было: Register()
        // заносил с буквой диска только ближайшую папку файла, перечень по «fresh» до повторного обхода был пуст.
        IWriter* fresh = FS.w_open("$app_data_root$", "fresh\\inner\\f.txt");
        REQUIRE(fresh != nullptr);
        fresh->w_u8(1);
        FS.w_close(fresh);
        FS_FileSet fresh_files;
        CHECK(FS.file_list(fresh_files, full("$app_data_root$", "fresh\\").c_str(), FS_ListFiles) == 1);
        fresh_files.clear();
        CHECK(FS.file_list(fresh_files, full("$app_data_root$", "fresh\\inner\\").c_str(), FS_ListFiles) == 1);

        // удаление папки: с файлами только по разрешению
        IWriter* deep = FS.w_open_ex("$app_data_root$", "saves\\sub\\deep.txt");
        REQUIRE(deep != nullptr);
        deep->w_string("deep");
        FS.w_close(deep);
        const std::string folder = full("$app_data_root$", "saves\\");
        const std::string deep_file = full("$app_data_root$", "saves\\sub\\deep.txt");
        CHECK(on_disk(deep_file));

        CHECK_FALSE(FS.dir_delete(folder.c_str(), false));
        CHECK(FS.exist(slot.c_str()));
        CHECK(on_disk(slot));

        CHECK(FS.dir_delete(folder.c_str(), true));
        CHECK_FALSE(FS.exist(slot.c_str()));
        CHECK_FALSE(FS.exist(deep_file.c_str()));
        CHECK_FALSE(on_disk(slot));
        CHECK_FALSE(on_disk(deep_file));
        CHECK_FALSE(on_disk(folder));
    }

    TEST_CASE_FIXTURE(fs_sandbox, "a file that appeared on disk later: external access and rescan")
    {
        const std::string late = full("$game_config$", "late.ltx");
        const std::string late2 = full("$game_config$", "late2.ltx");
        write_file(stdfs::path(late), "[late]\r\n");
        write_file(stdfs::path(late2), "[late2]\r\n");

        // перечень собран при старте: нового файла в нём нет, но на диске он виден
        CHECK_FALSE(FS.exist(late.c_str()));
        const FileStatus external = FS.exist(late.c_str(), FSType::External);
        CHECK(external.Exists);
        CHECK(external.External);

        // открытие по имени находит файл на диске и заносит его в перечень
        IReader* reader = FS.r_open(late.c_str());
        REQUIRE(reader != nullptr);
        CHECK(reader->length() == 8);
        FS.r_close(reader);
        CHECK(FS.exist(late.c_str()));

        // повторный обход папки находит остальное и ничего не теряет
        CHECK_FALSE(FS.exist(late2.c_str()));
        FS.rescan_path(FS.get_path("$game_data$")->m_Path, true);
        CHECK(FS.exist(late2.c_str()));
        CHECK(FS.exist("$game_config$", "system.ltx"));
        CHECK(FS.exist("$game_config$", "weapons\\ak.ltx"));
        FS_FileSet files;
        CHECK(FS.file_list(files, "$game_data$", FS_ListFiles) == 7);
    }
}

#endif // XR_PLATFORM_WINDOWS

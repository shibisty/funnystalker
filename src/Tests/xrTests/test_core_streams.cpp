// net1435: потоки xrCore в памяти - CMemoryWriter и IReader, блоки (chunk). В этом формате лежат уровни, модели,
// all.spawn и сейвы; файловая система для теста не нужна.
#include "tests.h"

#include "Core/xrCore/FS.h"

#include <string>

TEST_SUITE("core_streams")
{
    TEST_CASE("typed values written to memory are read back in the same order")
    {
        CMemoryWriter writer;
        writer.w_u8(200);
        writer.w_u16(60000);
        writer.w_u32(0xDEADBEEF);
        writer.w_u64(0x0123456789ABCDEFull);
        writer.w_s8(-5);
        writer.w_s16(-1234);
        writer.w_s32(-123456);
        writer.w_float(1.25f);
        Fvector3 vector;
        vector.set(1.f, -2.f, 3.5f);
        writer.w_fvector3(vector);
        writer.w_stringZ("zero terminated");
        writer.w_string("line one");
        writer.w_string("line two");

        // 1 + 2 + 4 + 8 + 1 + 2 + 4 + 4 + 12 + 16 + 10 + 10
        REQUIRE(writer.size() == 74);
        CHECK(writer.tell() == 74);

        IReader reader(writer.pointer(), writer.size());
        CHECK(reader.length() == 74);
        CHECK(reader.r_u8() == 200);
        CHECK(reader.r_u16() == 60000);
        CHECK(reader.r_u32() == 0xDEADBEEF);
        CHECK(reader.r_u64() == 0x0123456789ABCDEFull);
        CHECK(reader.r_s8() == -5);
        CHECK(reader.r_s16() == -1234);
        CHECK(reader.r_s32() == -123456);
        CHECK(reader.r_float() == 1.25f);
        Fvector3 read;
        reader.r_fvector3(read);
        CHECK(read.x == 1.f);
        CHECK(read.y == -2.f);
        CHECK(read.z == 3.5f);

        xr_string text;
        reader.r_stringZ(text);
        CHECK(text == "zero terminated");
        string64 line;
        reader.r_string(line, sizeof(line));
        CHECK(std::string(line) == "line one");
        reader.r_string(text);
        CHECK(text == "line two");

        CHECK(reader.eof());
        CHECK(reader.elapsed() == 0);
        CHECK(reader.tell() == 74);

        reader.seek(1);
        CHECK(reader.r_u16() == 60000);
        reader.rewind();
        CHECK(reader.r_u8() == 200);
    }

    TEST_CASE("seek back overwrites in place and does not shorten the stream")
    {
        CMemoryWriter writer;
        writer.w_u32(1);
        writer.w_u32(2);
        writer.w_u32(3);
        writer.seek(4);
        writer.w_u32(20);
        CHECK(writer.tell() == 8);
        CHECK(writer.size() == 12);

        IReader reader(writer.pointer(), writer.size());
        CHECK(reader.r_u32() == 1);
        CHECK(reader.r_u32() == 20);
        CHECK(reader.r_u32() == 3);
    }

    TEST_CASE("text lines: both line endings, blank lines are swallowed, the last line needs no ending")
    {
        std::string text = "first\r\nsecond\n\r\n\r\nthird";
        IReader reader(text.data(), text.size());
        xr_string line;
        reader.r_string(line);
        CHECK(line == "first");
        reader.r_string(line);
        CHECK(line == "second");
        reader.r_string(line); // пустые строки между «second» и «third» отдельно не выдаются
        CHECK(line == "third");
        CHECK(reader.eof());
    }

    TEST_CASE("chunks: found by id in any order, nested, absent ones are reported")
    {
        CMemoryWriter writer;
        writer.open_chunk(1);
        writer.w_u32(111);
        writer.close_chunk();

        writer.open_chunk(7);
        {
            writer.open_chunk(0);
            writer.w_stringZ("inner zero");
            writer.close_chunk();
            writer.open_chunk(1);
            writer.w_u16(42);
            CHECK(writer.chunk_size() == 2);
            writer.close_chunk();
        }
        writer.close_chunk();

        u32 payload = 333;
        writer.w_chunk(3, &payload, sizeof(payload));
        CHECK(writer.chunk_size() == 0); // открытых блоков не осталось

        // блок = id (4) + размер (4) + данные: 12 + (8 + 19 + 10) + 12
        REQUIRE(writer.size() == 61);

        IReader reader(writer.pointer(), writer.size());
        CHECK(reader.find_chunk(3) == 4);
        CHECK(reader.r_u32() == 333);
        CHECK(reader.find_chunk(1) == 4); // поиск назад по потоку тоже работает
        CHECK(reader.r_u32() == 111);
        CHECK(reader.find_chunk(7) == 29);
        CHECK(reader.find_chunk(99) == 0);
        CHECK(reader.open_chunk(99) == nullptr);

        u32 copied = 0;
        CHECK(reader.r_chunk(3, &copied));
        CHECK(copied == 333);
        CHECK_FALSE(reader.r_chunk(99, &copied));

        IReader* outer = reader.open_chunk(7);
        REQUIRE(outer != nullptr);
        CHECK(outer->length() == 29);
        CHECK(outer->find_chunk(3) == 0); // вложенный читатель видит только свои блоки

        IReader* inner = outer->open_chunk(0);
        REQUIRE(inner != nullptr);
        xr_string text;
        inner->r_stringZ(text);
        CHECK(text == "inner zero");
        CHECK(inner->eof());
        inner->close();

        inner = outer->open_chunk(1);
        REQUIRE(inner != nullptr);
        CHECK(inner->r_u16() == 42); // id 1 внутри блока 7 - не тот же блок, что id 1 снаружи
        inner->close();
        outer->close();
    }

    TEST_CASE("chunk iterator walks the chunks in file order")
    {
        CMemoryWriter writer;
        for (u32 id : { 5u, 2u, 9u })
        {
            writer.open_chunk(id);
            writer.w_u32(id * 10);
            writer.close_chunk();
        }

        IReader reader(writer.pointer(), writer.size());
        xr_vector<u32> ids;
        xr_vector<u32> values;
        u32 id = 0;
        for (IReader* chunk = reader.open_chunk_iterator(id); chunk; chunk = reader.open_chunk_iterator(id, chunk))
        {
            ids.push_back(id);
            values.push_back(chunk->r_u32());
        }
        REQUIRE(ids.size() == 3);
        CHECK(ids[0] == 5);
        CHECK(ids[1] == 2);
        CHECK(ids[2] == 9);
        CHECK(values[0] == 50);
        CHECK(values[1] == 20);
        CHECK(values[2] == 90);
    }
}

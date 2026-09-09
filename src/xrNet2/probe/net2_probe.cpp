////////////////////////////////////////////////////////////////////////////
//	Module 		: net2_probe.cpp
//	Created 	: 08.09.2026
//	Description : Признак приёмки шага 7: два процесса, 30 Гц, RTT и потери
////////////////////////////////////////////////////////////////////////////

// Стенд намеренно не зависит от движка. Он проверяет ровно то, что записано
// признаком приёмки шага 7, и ничего сверх: два процесса держат обмен на 30 Гц
// по loopback, RTT и потери попадают в лог.
//
//   net2_probe server [порт]
//   net2_probe client [адрес] [порт] [секунд]
//
// Клиент шлёт по ненадёжному каналу пакет с номером и меткой времени, сервер
// отражает его обратно. Клиент считает пришедшие обратно и меряет задержку сам,
// но печатает рядом и то, что говорит транспорт: два независимых источника
// одного числа - единственный способ заметить, что один из них врёт.

#include "../xrNet2.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
using clock_type = std::chrono::steady_clock;

std::uint64_t now_us()
{
    return std::uint64_t(
        std::chrono::duration_cast<std::chrono::microseconds>(clock_type::now().time_since_epoch()).count());
}

struct ping
{
    std::uint32_t sequence;
    std::uint64_t sent_us;
};

std::atomic<int> g_connected{ 0 };
xrNet2::peer_id g_peer = xrNet2::invalid_peer;

void on_peer(xrNet2::peer_id peer, xrNet2::peer_event event, const char* reason, void*)
{
    if (event == xrNet2::peer_event::connected)
    {
        g_peer = peer;
        g_connected.store(1);
        std::printf("* peer %u connected\n", peer);
        return;
    }

    g_connected.store(0);
    std::printf("! peer %u disconnected: %s\n", peer, reason ? reason : "");
}

void pump(xrNet2::host& h, bool echo)
{
    xrNet2::message msgs[64];
    const std::uint32_t count = h.receive(msgs, 64);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (echo)
            h.send(msgs[i].from, msgs[i].via, msgs[i].data, msgs[i].size);

        h.release(msgs[i]);
    }
}

int run_server(std::uint16_t port)
{
    char error[256] = {};
    if (!xrNet2::initialize(error, sizeof(error)))
    {
        std::printf("! init failed: %s\n", error);
        return 1;
    }

    xrNet2::host* const h = xrNet2::create_host();
    if (!h || !h->listen(port))
    {
        std::printf("! listen on %u failed\n", port);
        return 1;
    }

    h->set_peer_callback(&on_peer, nullptr);
    std::printf("* server listening on %u, 30 Hz, Ctrl+C to stop\n", port);

    // Сервер отражает немедленно и опрашивается часто. Первая версия спала те же
    // 33 мс, что и клиент, и тогда измеренный RTT был суммой двух периодов сна,
    // то есть числом про стенд, а не про транспорт: 33.65 мс при ping=0 у самого
    // GNS. Темп задаёт клиент; сервер обязан только не задерживать.
    std::uint64_t next_report = now_us() + 1000 * 1000;

    for (;;)
    {
        h->poll();
        pump(*h, true);

        // Сервер печатает свою статистику не для красоты: q_remote у клиента
        // держится -1 («данных нет»), и понять, не ходят ли отчёты о качестве
        // только в одну сторону, можно лишь посмотрев на второй конец.
        if (now_us() >= next_report && g_peer != xrNet2::invalid_peer)
        {
            next_report += 1000 * 1000;

            xrNet2::stats s{};
            if (h->get_stats(g_peer, s))
                std::printf("server: ping=%dms q_local=%.3f q_remote=%.3f in=%.0fB/s out=%.0fB/s\n", s.ping_ms,
                    double(s.quality_local), double(s.quality_remote), double(s.in_bytes_per_sec),
                    double(s.out_bytes_per_sec));
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

int run_client(const char* address, std::uint16_t port, int seconds)
{
    char error[256] = {};
    if (!xrNet2::initialize(error, sizeof(error)))
    {
        std::printf("! init failed: %s\n", error);
        return 1;
    }

    xrNet2::host* const h = xrNet2::create_host();
    if (!h)
        return 1;

    h->set_peer_callback(&on_peer, nullptr);

    const xrNet2::peer_id peer = h->connect(address, port);
    if (peer == xrNet2::invalid_peer)
    {
        std::printf("! connect to %s:%u failed\n", address, port);
        return 1;
    }

    // Ждём установления, но не вечно: молчаливое зависание здесь выглядело бы
    // как «работает медленно», а это разные диагнозы.
    const std::uint64_t deadline = now_us() + 5ull * 1000 * 1000;
    while (!g_connected.load() && now_us() < deadline)
    {
        h->poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    if (!g_connected.load())
    {
        std::printf("! no connection after 5 s\n");
        return 1;
    }

    std::uint32_t sent = 0;
    std::uint32_t received = 0;
    std::uint64_t rtt_sum_us = 0;
    std::uint64_t rtt_max_us = 0;

    // Потери считаются по отправленным раньше окна ожидания, а не по всем.
    // Первая версия делила (sent - received) на sent и показывала «3.23%,
    // 1.64%, 1.10%...» - это был один пакет, всегда находящийся в полёте, а
    // убывание процента было просто 1/N. Настоящие потери там были нулевые.
    constexpr std::uint64_t grace_us = 500 * 1000;
    std::vector<std::uint64_t> sent_at;   // индекс - номер пакета
    std::vector<bool> returned;
    std::uint32_t lost = 0;
    std::uint32_t judged = 0;

    const std::uint64_t finish = now_us() + std::uint64_t(seconds) * 1000 * 1000;
    std::uint64_t next_report = now_us() + 1000 * 1000;

    // Темп отправки и темп опроса разведены намеренно, и это вторая половина
    // той же ошибки, что была у сервера. Пока цикл был «отправить - поспать 33
    // мс - прочитать», измеренный RTT равнялся периоду сна при любом, сколь
    // угодно быстром транспорте: эхо приходило через доли миллисекунды, а
    // читалось на следующей итерации. Так устроен и настоящий клиент: рисует с
    // частотой кадров, шлёт с частотой тика.
    constexpr std::uint64_t send_period_us = 1000000 / 30;
    std::uint64_t next_send = now_us();

    while (now_us() < finish)
    {
        h->poll();

        if (now_us() < next_send)
        {
            // Принять и разобрать пришедшее надо и в этой итерации, иначе
            // задержка снова окажется числом про стенд.
            xrNet2::message idle[64];
            const std::uint32_t idle_count = h->receive(idle, 64);
            for (std::uint32_t i = 0; i < idle_count; ++i)
            {
                if (idle[i].size == sizeof(ping))
                {
                    ping echoed{};
                    std::memcpy(&echoed, idle[i].data, sizeof(echoed));

                    const std::uint64_t rtt = now_us() - echoed.sent_us;
                    rtt_sum_us += rtt;
                    if (rtt > rtt_max_us)
                        rtt_max_us = rtt;
                    ++received;

                    if (echoed.sequence < returned.size())
                        returned[echoed.sequence] = true;
                }

                h->release(idle[i]);
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        next_send += send_period_us;

        ping p{ sent, now_us() };
        if (h->send(peer, xrNet2::channel::unreliable, &p, sizeof(p)))
        {
            sent_at.push_back(p.sent_us);
            returned.push_back(false);
            ++sent;
        }

        xrNet2::message msgs[64];
        const std::uint32_t count = h->receive(msgs, 64);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (msgs[i].size == sizeof(ping))
            {
                ping echoed{};
                std::memcpy(&echoed, msgs[i].data, sizeof(echoed));

                const std::uint64_t rtt = now_us() - echoed.sent_us;
                rtt_sum_us += rtt;
                if (rtt > rtt_max_us)
                    rtt_max_us = rtt;
                ++received;

                if (echoed.sequence < returned.size())
                    returned[echoed.sequence] = true;
            }

            h->release(msgs[i]);
        }

        // Подводим итог по тем, чьё окно ожидания истекло.
        while (judged < sent && now_us() - sent_at[judged] > grace_us)
        {
            if (!returned[judged])
                ++lost;
            ++judged;
        }

        if (now_us() >= next_report)
        {
            next_report += 1000 * 1000;

            xrNet2::stats s{};
            h->get_stats(peer, s);

            // Своё измерение и транспортное печатаются рядом намеренно. Если они
            // разойдутся - врёт одно из двух, и это надо увидеть сразу, а не
            // выяснять потом, какому числу верить.
            // Своё измерение и транспортное печатаются рядом намеренно. Если они
            // разойдутся - врёт одно из двух, и это надо увидеть сразу, а не
            // выяснять потом, какому числу верить. Первый же прогон именно так
            // и вскрыл, что врало моё.
            //
            // bytes/packet считается отдельно: это накладные расходы кадра, и
            // они прямо задают, имеет ли смысл слать каждому NPC свой пакет.
            const double out_per_packet = s.out_packets_per_sec > 0.f
                ? double(s.out_bytes_per_sec) / double(s.out_packets_per_sec) : 0.0;

            std::printf("sent=%u judged=%u lost=%u (%.2f%%) rtt_avg=%.2fms rtt_max=%.2fms | "
                        "gns: ping=%dms q_local=%.3f q_remote=%.3f out=%.0fB/s (%.1fB/pkt) in=%.0fB/s pend=%d\n",
                sent, judged, lost, judged ? 100.0 * double(lost) / double(judged) : 0.0,
                received ? double(rtt_sum_us) / double(received) / 1000.0 : 0.0, double(rtt_max_us) / 1000.0,
                s.ping_ms, double(s.quality_local), double(s.quality_remote), double(s.out_bytes_per_sec),
                out_per_packet, double(s.in_bytes_per_sec), s.pending_unreliable);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::printf("--- итог: отправлено %u, зачтено %u, потеряно %u (%.2f%%), средний RTT %.2f мс\n", sent, judged,
        lost, judged ? 100.0 * double(lost) / double(judged) : 0.0,
        received ? double(rtt_sum_us) / double(received) / 1000.0 : 0.0);

    xrNet2::destroy_host(h);
    xrNet2::shutdown();
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("использование:\n  net2_probe server [порт]\n  net2_probe client [адрес] [порт] [секунд]\n");
        return 2;
    }

    if (std::strcmp(argv[1], "server") == 0)
        return run_server(std::uint16_t(argc > 2 ? std::atoi(argv[2]) : 27015));

    if (std::strcmp(argv[1], "client") == 0)
    {
        const char* address = argc > 2 ? argv[2] : "127.0.0.1";
        const std::uint16_t port = std::uint16_t(argc > 3 ? std::atoi(argv[3]) : 27015);
        const int seconds = argc > 4 ? std::atoi(argv[4]) : 10;
        return run_client(address, port, seconds);
    }

    std::printf("! неизвестная команда: %s\n", argv[1]);
    return 2;
}

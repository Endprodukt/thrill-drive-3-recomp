#include "td3_outputs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

namespace
{
    constexpr size_t kCount = static_cast<size_t>(td3::Output::Count);
    constexpr size_t kClients = 16;
    const char *const kNames[kCount] = {"START", "LEFT", "RIGHT", "WHEEL MOTOR"};

    // Eigener Thread: Fensternachrichten (Windows) oder die Verbindungen (Netzwerk); setOutput setzt nur die Werte.
    struct Server
    {
        int mode = 0, port = 8000;
        std::string game;
        std::thread thread;
        std::atomic<bool> quit{false}, up{false}, ok{false};
        std::atomic<long> value[kCount]{};

        HWND hwnd = nullptr;
        UINT omStart = 0, omStop = 0, omUpdate = 0, omRegister = 0, omUnregister = 0, omGetId = 0;
        struct Client
        {
            HWND hwnd;
            LPARAM id;
        } clients[kClients]{};
        size_t clientCount = 0;

        SOCKET listener = INVALID_SOCKET;
        SOCKET sockets[kClients];
        size_t socketCount = 0;

        static Server *&self()
        {
            static Server *server = nullptr;
            return server;
        }

        const char *name(LPARAM id) const
        {
            if (id == 0)
                return game.c_str();
            return id >= 1 && static_cast<size_t>(id) <= kCount ? kNames[id - 1] : "";
        }

#ifdef _WIN32
        void sendId(HWND to, LPARAM id)
        {
            const char *text = name(id);
            size_t length = std::strlen(text);
            char buffer[4 + 128];
            const uint32_t id32 = static_cast<uint32_t>(id);
            length = length < sizeof(buffer) - 5 ? length : sizeof(buffer) - 5;
            std::memcpy(buffer, &id32, 4);
            std::memcpy(buffer + 4, text, length);
            buffer[4 + length] = 0;
            COPYDATASTRUCT data{};
            data.dwData = 1; // COPYDATA_MESSAGE_ID_STRING
            data.cbData = static_cast<DWORD>(4 + length + 1);
            data.lpData = buffer;
            SendMessageTimeoutA(to, WM_COPYDATA, reinterpret_cast<WPARAM>(hwnd), reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 200, nullptr);
        }

        static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wp, LPARAM lp)
        {
            Server *s = self();
            if (s && s->omRegister && message == s->omRegister)
            {
                size_t i = 0;
                while (i < s->clientCount && s->clients[i].hwnd != reinterpret_cast<HWND>(wp))
                    ++i;
                if (i == s->clientCount && s->clientCount < kClients)
                    ++s->clientCount;
                if (i < kClients)
                {
                    s->clients[i] = {reinterpret_cast<HWND>(wp), lp};
                    for (size_t k = 0; k < kCount; ++k)
                        PostMessageA(reinterpret_cast<HWND>(wp), s->omUpdate, k + 1, s->value[k]);
                }
                return 1;
            }
            if (s && s->omUnregister && message == s->omUnregister)
            {
                for (size_t i = 0; i < s->clientCount; ++i)
                    if (s->clients[i].hwnd == reinterpret_cast<HWND>(wp))
                    {
                        s->clients[i] = s->clients[--s->clientCount];
                        break;
                    }
                return 1;
            }
            if (s && s->omGetId && message == s->omGetId)
            {
                s->sendId(reinterpret_cast<HWND>(wp), lp);
                return 1;
            }
            return DefWindowProcA(window, message, wp, lp);
        }

        bool openWindow()
        {
            omStart = RegisterWindowMessageA("MAMEOutputStart");
            omStop = RegisterWindowMessageA("MAMEOutputStop");
            omUpdate = RegisterWindowMessageA("MAMEOutputUpdateState");
            omRegister = RegisterWindowMessageA("MAMEOutputRegister");
            omUnregister = RegisterWindowMessageA("MAMEOutputUnregister");
            omGetId = RegisterWindowMessageA("MAMEOutputGetIDString");
            WNDCLASSA wc{};
            wc.lpfnWndProc = windowProc;
            wc.hInstance = GetModuleHandleA(nullptr);
            wc.lpszClassName = "MAMEOutput";
            RegisterClassA(&wc);
            self() = this;
            // Ein Fenster, das nie gezeigt wird: die Programme finden es mit FindWindow
            hwnd = CreateWindowExA(0, "MAMEOutput", "MAMEOutput", WS_OVERLAPPEDWINDOW, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
            if (!hwnd)
                return false;
            PostMessageA(HWND_BROADCAST, omStart, reinterpret_cast<WPARAM>(hwnd), 0);
            return true;
        }

        void closeWindow()
        {
            if (!hwnd)
                return;
            PostMessageA(HWND_BROADCAST, omStop, reinterpret_cast<WPARAM>(hwnd), 0);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
#else // MameHooker gibt es nur unter Windows
        bool openWindow() { return false; }
        void closeWindow() {}
#endif

        bool openNetwork()
        {
            WSADATA wsa;
            if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
                return false;
            listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listener == INVALID_SOCKET)
                return false;
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(static_cast<u_short>(port));
            address.sin_addr.s_addr = INADDR_ANY; // wie MAME: auch Lampenprogramme auf einem anderen PC
            if (bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 || listen(listener, 4) != 0)
            {
                closesocket(listener);
                listener = INVALID_SOCKET;
                return false;
            }
            u_long nonBlocking = 1;
            ioctlsocket(listener, FIONBIO, &nonBlocking);
            for (SOCKET &s : sockets)
                s = INVALID_SOCKET;
            return true;
        }

        void sendLine(size_t c, const char *key, const char *text)
        {
            char line[160];
            const int n = std::snprintf(line, sizeof(line), "%s = %s\r", key, text);
            if (n <= 0 || sockets[c] == INVALID_SOCKET)
                return;
            if (send(sockets[c], line, n, 0) != n)
            {
                closesocket(sockets[c]);
                sockets[c] = INVALID_SOCKET;
            }
        }

        void sendValue(size_t c, size_t i, long v)
        {
            char text[24];
            std::snprintf(text, sizeof(text), "%ld", v);
            sendLine(c, kNames[i], text);
        }

        void acceptClients()
        {
            SOCKET s;
            while ((s = accept(listener, nullptr, nullptr)) != INVALID_SOCKET)
            {
                u_long blocking = 0;
                ioctlsocket(s, FIONBIO, &blocking);
                size_t c = 0;
                while (c < socketCount && sockets[c] != INVALID_SOCKET)
                    ++c;
                if (c == socketCount && socketCount < kClients)
                    ++socketCount;
                if (c >= kClients)
                {
                    closesocket(s);
                    continue;
                }
                sockets[c] = s;
                sendLine(c, "mame_start", game.c_str());
                for (size_t i = 0; i < kCount; ++i)
                    sendValue(c, i, value[i]);
            }
        }

        void closeNetwork()
        {
            for (size_t c = 0; c < socketCount; ++c)
                if (sockets[c] != INVALID_SOCKET)
                {
                    send(sockets[c], "mame_stop = 1\r", 14, 0);
                    closesocket(sockets[c]);
                }
            socketCount = 0;
            if (listener != INVALID_SOCKET)
                closesocket(listener);
            listener = INVALID_SOCKET;
            WSACleanup();
        }

        void run()
        {
            ok = mode == 1 ? openWindow() : openNetwork();
            up = true;
            if (!ok)
                return;
            long sent[kCount];
            for (size_t i = 0; i < kCount; ++i)
                sent[i] = value[i];
            while (!quit)
            {
#ifdef _WIN32
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
                MSG message;
                while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&message);
                    DispatchMessageA(&message);
                }
#else
                Sleep(10);
#endif
                if (mode == 2)
                    acceptClients();
                for (size_t i = 0; i < kCount; ++i)
                {
                    const long v = value[i];
                    if (v == sent[i])
                        continue;
                    sent[i] = v;
#ifdef _WIN32
                    if (mode == 1)
                        for (size_t c = 0; c < clientCount; ++c)
                            PostMessageA(clients[c].hwnd, omUpdate, i + 1, v);
                    else
#endif
                        for (size_t c = 0; c < socketCount; ++c)
                            sendValue(c, i, v);
                }
            }
            if (mode == 1)
                closeWindow();
            else
                closeNetwork();
        }

        ~Server() { stop(); }

        void stop()
        {
            if (thread.joinable())
            {
                quit = true;
                thread.join();
            }
        }
    };

    Server g_server;
}

namespace td3
{
    const char *outputName(Output output) { return kNames[static_cast<size_t>(output)]; }

    bool startOutputs(int mode, int port, const std::string &gameName)
    {
        stopOutputs();
        if (mode != 1 && mode != 2)
            return false;
        g_server.mode = mode;
        g_server.port = port;
        g_server.game = gameName;
        g_server.quit = false;
        g_server.up = false;
        g_server.ok = false;
        g_server.thread = std::thread([] { g_server.run(); });
        for (int i = 0; i < 200 && !g_server.up; ++i)
            Sleep(5);
        std::printf("[td3:outputs] %s %s\n", mode == 1 ? "windows" : "network", g_server.ok ? "ready" : "failed");
        return g_server.ok;
    }

    void stopOutputs() { g_server.stop(); }

    void setOutput(Output output, long value) { g_server.value[static_cast<size_t>(output)] = value; }
}

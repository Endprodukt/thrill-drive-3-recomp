// Launcher: zeigt die Einstellungen (src/td3_menu.cpp), speichert sie und startet das Spiel.
// Fenster und Aufbau wie beim MidV Recomp Launcher. Der Launcher liegt im Projektordner, alle Pfade gehen von dort aus.
// Im Release-Paket liegt das Spiel als "Thrill Drive 3.exe" daneben und der Ordner work heißt data.
#include "disc.h"
#include "readout.h"
#include "room_page.h"
#include "td3_link.h"
#include "td3_menu.h"
#include "td3_restart.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#ifdef _WIN32
#include "imgui_impl_win32.h"
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_WINDOWS_UTF8
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <GL/gl.h>
#else
#include "launcher/window.h" // (linux/launcher: das Fenster und was sonst Windows beantwortet)
#include <GL/gl.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

namespace fs = std::filesystem;

namespace
{
#ifdef _WIN32
    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wp, LPARAM lp)
    {
        if (ImGui_ImplWin32_WndProcHandler(window, message, wp, lp))
            return 1;
        if (message == WM_CLOSE)
        {
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
#endif

    struct Picture
    {
        GLuint texture = 0;
        int width = 0, height = 0;
        float aspect() const { return static_cast<float>(width) / static_cast<float>(height); }
    };

    Picture makePicture(stbi_uc *pixels, int width, int height)
    {
        Picture p;
        if (!pixels)
            return p;
        p.width = width;
        p.height = height;
        glGenTextures(1, &p.texture);
        glBindTexture(GL_TEXTURE_2D, p.texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); // GL_CLAMP_TO_EDGE
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p.width, p.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        stbi_image_free(pixels);
        return p;
    }

    Picture loadPicture(const fs::path &path)
    {
        int width = 0, height = 0, channels = 0;
        stbi_uc *pixels = stbi_load(reinterpret_cast<const char *>(path.u8string().c_str()), &width, &height, &channels, 4);
        return makePicture(pixels, width, height);
    }

    // Logo und Ladebildschirm stecken in der EXE (launcher.rc)
    Picture loadResource(const wchar_t *name)
    {
        const auto data = td3::exeResource(name);
        int width = 0, height = 0, channels = 0;
        stbi_uc *pixels = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &width, &height, &channels, 4);
        return makePicture(pixels, width, height);
    }

    // Das Bild füllt das Fenster, beschnitten statt verzerrt.
    void drawBackdrop(const Picture &p, const ImGuiViewport &view)
    {
        ImVec2 uv0(0, 0), uv1(1, 1);
        const float k = (view.Size.x / view.Size.y) / p.aspect();
        if (k > 1.0f)
            uv0.y = (1.0f - 1.0f / k) * 0.5f, uv1.y = 1.0f - uv0.y;
        else
            uv0.x = (1.0f - k) * 0.5f, uv1.x = 1.0f - uv0.x;
        ImGui::GetBackgroundDrawList()->AddImage(static_cast<ImTextureID>(p.texture), view.Pos,
                                                 ImVec2(view.Pos.x + view.Size.x, view.Pos.y + view.Size.y), uv0, uv1);
    }

#ifdef _WIN32
    HANDLE g_game = nullptr; // das Spiel eines öffentlichen Raums: der Launcher wartet auf sein Ende (er hält die Leitung)
#endif

    bool startGame(const fs::path &data, const fs::path &game)
    {
        const fs::path folder = data / "elf";
        std::error_code ec;
        fs::create_directories(data / "save", ec);
        fs::rename(folder / "run.log", folder / "run.previous.log", ec); // das Log vom letzten Mal bleibt einmal liegen
#ifdef _WIN32
        // (das Spiel erfährt, dass hier jemand auf sein Ende wartet und es für einen Neustart wieder startet)
        SetEnvironmentVariableW(L"TD3_WAITED", launcher::roomHoldsLine() ? L"1" : nullptr);
        // Ohne Konsolenfenster; die Ausgaben stehen in elf/run.log.
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        const HANDLE log = CreateFileW((folder / "run.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOW start{};
        start.cb = sizeof(start);
        if (log != INVALID_HANDLE_VALUE)
        {
            start.dwFlags = STARTF_USESTDHANDLES;
            start.hStdOutput = start.hStdError = log;
        }
        std::wstring command = L"\"" + game.wstring() + L"\" td3.elf";
        PROCESS_INFORMATION process{};
        const BOOL ok = CreateProcessW(game.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &start, &process);
        if (log != INVALID_HANDLE_VALUE)
            CloseHandle(log);
        if (!ok)
            return false;
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        if (launcher::roomHoldsLine())
            g_game = process.hProcess;
        else
            CloseHandle(process.hProcess);
        return true;
#else
        return launcher::start(game, "td3.elf", folder, folder / "run.log", launcher::roomHoldsLine());
#endif
    }

#ifdef _WIN32
    constexpr const char *kSetupPackage = "data/launcher/setup.pak";
#else
    constexpr const char *kSetupPackage = "data/launcher/setup-linux.pak"; // (ein von Windows kopierter Ordner data hat seinen eigenen)
#endif

    // Das Festplattenabbild im Ordner roms, auch in einem Unterordner, wie MAME es ablegt
    fs::path findDisk(const fs::path &folder)
    {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (_wcsicmp(it->path().extension().c_str(), L".chd") == 0)
                return it->path();
        return {};
    }

    // Der Nutzer zeigt auf sein Abbild, etwa im Ordner von MAME.
    fs::path chooseDisk(HWND owner)
    {
#ifdef _WIN32
        wchar_t name[MAX_PATH * 4]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = owner;
        dialog.lpstrFilter = L"Disk image (*.chd)\0*.chd\0";
        dialog.lpstrFile = name;
        dialog.nMaxFile = static_cast<DWORD>(std::size(name));
        dialog.lpstrTitle = L"d44_jab_20050316.chd of MAME's set thrild3j";
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&dialog) ? fs::path(name) : fs::path();
#else
        (void)owner;
        return launcher::chooseFile("Disk image (*.chd)", "chd");
#endif
    }

    // Legt die Programmdateien, die in dem Ordner liegen, an ihren Platz.
    void importProgramFiles(const fs::path &folder, const fs::path &elf, bool subfolders)
    {
        std::error_code ec;
        const fs::path targets[] = {elf / "td3.elf", elf / "iop/cri_adxi.irx", elf / "iop/korgivag.irx", elf / "iop/libsd.irx"};
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        {
            if (!subfolders)
                it.disable_recursion_pending();
            for (const fs::path &target : targets)
                if (std::error_code failed; _wcsicmp(it->path().filename().c_str(), target.filename().c_str()) == 0 && !fs::exists(target, failed))
                    fs::copy_file(it->path(), target, failed);
        }
    }

    // Prüfhilfe: TD3_LAUNCHER_SHOT=<Datei> legt ein Bild des Fensters ab und beendet den Launcher, TD3_LAUNCHER_PAGE wählt die Seite, TD3_LAUNCHER_TAB den Reiter.
    void saveShot(const char *path, int width, int height)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        stbi_flip_vertically_on_write(1);
        stbi_write_png(path, width, height, 3, pixels.data(), width * 3);
    }
}

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
#else
int main()
#endif
{
#ifdef _WIN32
    ImGui_ImplWin32_EnableDpiAwareness();
#endif
    wchar_t own[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, own, static_cast<DWORD>(std::size(own)));
    const fs::path root = fs::path(own).parent_path();
    std::error_code ec;
    fs::current_path(root, ec);
#ifdef _WIN32
    fs::path game = root / "Thrill Drive 3.exe";
#else
    fs::path game = root / "Thrill Drive 3";
#endif
    const bool release = fs::exists(game, ec);
    if (!release)
        game = root / "tools/ext/PS2Recomp/out/ninja/ps2xRuntime/ps2EntryRunner.exe";
    // Unter RecompLauncher (recomplauncher.json) liegt alles, was entsteht, in dessen Datenordner: er bleibt bei Updates.
    const wchar_t *given = _wgetenv(L"RECOMPLAUNCHER_DATA");
    const fs::path data = given && *given ? fs::path(given) : root / (release ? "data" : "work");
    if (data.parent_path() != root) // das Spiel sucht die Einstellungen sonst zwei Ordner über seinem Arbeitsordner
        SetEnvironmentVariableW(L"TD3_INI", (root / "thrilldrive3.ini").c_str());
    // Angaben der Form --name=wert (RecompLauncher gibt jede Datei des Spielers als eine solche Angabe weiter)
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const auto option = [&](const wchar_t *name) -> std::wstring {
        const size_t n = std::wcslen(name);
        for (int i = 1; argv && i < argc; i++)
            if (std::wcsncmp(argv[i], name, n) == 0 && (argv[i][n] == L'=' || argv[i][n] == 0))
                return argv[i][n] ? std::wstring(argv[i] + n + 1) : std::wstring(L"1");
        return {};
    };
    fs::create_directories(data / "elf" / "iop", ec);
    if (release)
    {
        fs::create_directories(root / "roms", ec);
        importProgramFiles(root / "roms", data / "elf", true);
    }
    fs::path disk = findDisk(root / "roms");
    td3::MachineFiles machine;
    const fs::path elf = data / "elf", emulator = root / kSetupPackage; // der PCSX2-Fork für den ersten Start, als eine Datei
    const auto haveProgram = [&] {
        const fs::path iop = elf / "iop";
        for (const fs::path &file : {elf / "td3.elf", iop / "cri_adxi.irx", iop / "korgivag.irx", iop / "libsd.irx"})
            if (!fs::exists(file, ec))
                return false;
        return true;
    };
    if (release && !haveProgram())
        machine.search(root / "roms", true);

    td3::Settings settings;
    settings.load("thrilldrive3.ini");
    settings.readGameConfig((data / "save/nvram/config.xml").string()); // was zuletzt im Testmenü gewählt wurde
    td3::InputHub hub;
    td3::Controls controls(settings, hub);
    td3::Menu menu(settings, "thrilldrive3.ini", hub, controls);
    menu.configPath = (data / "save/nvram/config.xml").string();
    menu.networkPath = (data / "save/nvram/network.xml").string();
    settings.networkId = td3::readNetworkId(menu.networkPath);
    const auto check = [&](const char *what, const std::vector<fs::path> &paths, const char *missing) {
        const bool there = std::all_of(paths.begin(), paths.end(), [&](const fs::path &path) { return fs::exists(path, ec); });
        menu.checks.push_back({std::string(what) + (there ? ": found" : std::string(": missing - ") + missing), there});
        menu.canPlay = menu.canPlay && there;
    };
    const auto checkFiles = [&] {
        menu.checks.clear();
        menu.canPlay = true;
        check("Game program", {game}, release ? "unpack the whole package" : "run tools\\recompile.ps1");
        if (disk.empty() || fs::exists(data / "game", ec))
            check("Game data", {data / "game"}, "put d44_jab_20050316.chd (MAME's set thrild3j) into the folder \"roms\" or choose it here");
        else
            menu.checks.push_back({"Game data: " + std::string(reinterpret_cast<const char *>(disk.filename().u8string().c_str())) + " is unpacked at the first start (560 MB)", true});
        if (haveProgram())
            menu.checks.push_back({"Program files: found", true});
        else if (const std::string missing = machine.missing(); release && missing.empty() && !disk.empty() && fs::exists(emulator, ec))
            menu.checks.push_back({"Program files: are read from your files at the first start", true});
        else
        {
            menu.checks.push_back({"Program files: missing - " + (!release ? "run tools\\recompile.ps1"
                                                                  : missing.empty() ? std::string(disk.empty() ? "they come from the disk image" : "unpack the whole package")
                                                                                    : "put these into the folder \"roms\": " + missing), false});
            menu.canPlay = false;
        }
    };
    checkFiles();

    // Die Spieldaten holt PLAY beim ersten Start aus dem Festplattenabbild: in einem eigenen Thread, davor steht der Ladebildschirm.
    td3::InstallProgress progress;
    std::thread installer;
    std::atomic<bool> installed{false};
    bool installing = false;
    std::string installError;
    const auto install = [&] {
        std::error_code failed;
        installError.clear();
        if (!fs::exists(data / "game", failed))
            installError = disk.empty() ? "no disk image" : td3::installGameData(disk, data / "game", progress);
        if (installError.empty() && !haveProgram())
        {
            progress.stage = 1;
            installError = td3::readProgramFiles(disk, machine, emulator, data / "setup", elf, progress);
        }
    };
    menu.setup = [&] {
        if (release && !menu.canPlay)
        {
            if (ImGui::Button("Choose disk image ..."))
                if (const fs::path chosen = chooseDisk(menu.controls.window); !chosen.empty())
                {
                    disk = chosen;
                    importProgramFiles(chosen.parent_path(), data / "elf", false);
                    machine.search(chosen.parent_path(), false);
                    machine.search(chosen.parent_path().parent_path(), false); // MAME: roms/thrild3j/*.chd neben roms/*.zip
                    checkFiles();
                }
            ImGui::SameLine();
            if (ImGui::Button("Look again"))
            {
                importProgramFiles(root / "roms", data / "elf", true);
                disk = findDisk(root / "roms");
                machine.search(root / "roms", true);
                checkFiles();
            }
        }
        if (!installError.empty())
            ImGui::TextWrapped("Extracting the game files failed: %s", installError.c_str());
    };
    // Prüfhilfe: TD3_LAUNCHER_INSTALL richtet die Daten ohne Fenster ein
    if (std::getenv("TD3_LAUNCHER_INSTALL"))
    {
        install();
        if (FILE *f = std::fopen("install.log", "w"))
            std::fprintf(f, "%s\n", installError.empty() ? "ok" : installError.c_str()), std::fclose(f);
        return installError.empty() ? 0 : 1;
    }

    // Der Einrichtungsschritt für RecompLauncher: --prepare [--game=<Festplattenabbild>] [--files=<Ordner mit den übrigen Dateien>].
    // Ohne Fenster und ohne Fragen; schreibt "progress <0..1> <Text>", bei einer falschen Datei "wrong-input <Eingabe> <Grund>".
    if (!option(L"--prepare").empty())
    {
#ifdef _WIN32
        const HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
        const auto say = [&](const std::string &line) {
            DWORD written = 0;
            const std::string text = line + "\n";
            if (console && console != INVALID_HANDLE_VALUE)
                WriteFile(console, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        };
#else
        const auto say = [](const std::string &line) {
            std::printf("%s\n", line.c_str());
            std::fflush(stdout);
        };
#endif
        const auto utf8 = [](const fs::path &path) { const std::u8string text = path.u8string(); return std::string(text.begin(), text.end()); };
        if (fs::exists(data / "game", ec) && haveProgram())
        {
            say("progress 1 Already built");
            return 0;
        }
        say("progress 0 Looking at your files");
        // die übrigen Dateien: neben dem Abbild und einen Ordner darüber (wie MAME sie ablegt), oder im genannten Ordner
        const auto look = [&](const fs::path &folder, bool subfolders) {
            importProgramFiles(folder, elf, subfolders);
            machine.search(folder, subfolders);
        };
        if (const fs::path chosen = option(L"--game"); !chosen.empty())
        {
            if (!fs::is_regular_file(chosen, ec) || _wcsicmp(chosen.extension().c_str(), L".chd") != 0)
            {
                say("wrong-input game This is not a disk image. Choose d44_jab_20050316.chd of MAME's set thrild3j.");
                return 2;
            }
            // MAMEs Abbild trägt die Prüfsumme seines Inhalts im Kopf (CHD Version 5, ab Byte 84); sie gilt, wie immer es gepackt ist
            static const uint8_t kDiskSha1[20] = {0x5b, 0x70, 0x4e, 0x1f, 0x43, 0xc5, 0x1f, 0x9f, 0x85, 0xbc,
                                                  0x05, 0x6c, 0x87, 0xd4, 0x68, 0x2a, 0x64, 0x0d, 0xca, 0x9d};
            uint8_t head[104]{};
            if (FILE *f = _wfopen(chosen.c_str(), L"rb"))
            {
                const size_t read = std::fread(head, 1, sizeof(head), f);
                std::fclose(f);
                if (read != sizeof(head) || std::memcmp(head, "MComprHD", 8) != 0 || std::memcmp(head + 84, kDiskSha1, 20) != 0)
                {
                    say("wrong-input game This is not the hard disk of Thrill Drive 3. Choose d44_jab_20050316.chd of MAME's set thrild3j.");
                    return 2;
                }
            }
            disk = chosen;
            look(chosen.parent_path(), false);
            look(chosen.parent_path().parent_path(), false);
        }
        if (const fs::path files = option(L"--files"); !files.empty())
            look(fs::is_directory(files, ec) ? files : files.parent_path(), true);
        if (!fs::exists(data / "game", ec) && disk.empty())
        {
            say("wrong-input game The disk image is missing. Choose d44_jab_20050316.chd of MAME's set thrild3j.");
            return 2;
        }
        if (!haveProgram())
        {
            if (const std::string missing = machine.missing(); !missing.empty())
            {
                say("wrong-input files These files were not found beside the disk image: " + missing + ". Choose the folder that holds them.");
                return 2;
            }
            if (disk.empty() || !fs::exists(emulator, ec))
            {
                say(disk.empty() ? "wrong-input game The program files are read from the disk image: choose d44_jab_20050316.chd."
                                 : "A file of the package is missing (" + std::string(kSetupPackage) + "). Unpack the whole package.");
                return disk.empty() ? 2 : 1;
            }
        }
        std::thread worker([&] { install(); installed = true; });
        for (int tick = 0; !installed; tick++)
        {
            Sleep(250);
            if (tick % 8)
                continue;
            const uint64_t total = progress.total, done = progress.done;
            const double part = total ? std::min(1.0, static_cast<double>(done) / static_cast<double>(total)) : 0.5;
            char line[160];
            if (progress.stage == 0)
                std::snprintf(line, sizeof(line), "progress %.3f Unpacking the game data from your disk image", 0.02 + part * 0.6);
            else
                std::snprintf(line, sizeof(line), "progress %.3f Reading the program files from your machine's files (a few minutes)", 0.62 + part * 0.36);
            say(line);
        }
        worker.join();
        if (!installError.empty())
        {
            // Was am Abbild liegt, geht an dessen Zeile zurück; alles andere steht als Grund am Ende
            const bool copy = progress.stage == 0;
            say((copy ? "wrong-input game " : "") + installError + (copy ? " (" + utf8(disk.filename()) + ")" : ""));
            return copy ? 2 : 1;
        }
        say("progress 1 Ready");
        return 0;
    }

    // "Thrill Drive 3.exe" ohne Angabe ruft den Launcher mit -play auf: ist alles da, startet das Spiel sofort ohne Fenster,
    // sonst wie ein Druck auf PLAY (beim ersten Start mit Ladebildschirm) oder, wenn etwas fehlt, der Launcher selbst.
    const bool playArg = std::wcsstr(GetCommandLineW(), L" -play") != nullptr || !option(L"--play").empty();
    if (playArg && menu.canPlay && fs::exists(data / "game", ec) && haveProgram() && startGame(data, game))
        return 0;

#ifdef _WIN32
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, L"GLFW_ICON");
    wc.lpszClassName = L"ThrillDrive3Launcher";
    RegisterClassW(&wc);
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
#else
    const float scale = launcher::startWindows();
#endif
    menu.roomPage = [&] { launcher::drawRoomPage(menu, scale); };
#ifdef _WIN32
    RECT r{0, 0, static_cast<LONG>(1120 * scale), static_cast<LONG>(760 * scale)};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
#endif
    const char *shot = std::getenv("TD3_LAUNCHER_SHOT");
    if (const char *page = std::getenv("TD3_LAUNCHER_PAGE"))
        menu.page = static_cast<td3::Menu::Page>(std::clamp(std::atoi(page), 0, static_cast<int>(td3::Menu::PageCount) - 1));
#ifdef _WIN32
    const HWND window = CreateWindowW(wc.lpszClassName, L"Thrill Drive 3 Launcher", WS_OVERLAPPEDWINDOW | (shot ? 0 : WS_VISIBLE), CW_USEDEFAULT, CW_USEDEFAULT,
                                      r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
    const HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format);
    const HGLRC gl = wglCreateContext(dc);
    wglMakeCurrent(dc, gl);
#else
    const HWND window = launcher::openWindow("Thrill Drive 3 Launcher", static_cast<int>(1120 * scale), static_cast<int>(760 * scale), !shot);
    if (!window)
        return 1;
#endif

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
#ifdef _WIN32
    const std::string font = "C:/Windows/Fonts/segoeui.ttf";
#else
    const std::string font = (root / "fonts/Roboto-Medium.ttf").string();
#endif
    if (fs::exists(font, ec))
        io.Fonts->AddFontFromFileTTF(font.c_str(), 16.0f * scale);
    td3::applyMenuStyle(scale);
    menu.controls.window = window;
    if (const char *tab = std::getenv("TD3_LAUNCHER_TAB"))
        menu.controls.tab = std::atoi(tab);
    hub.init(window, settings.controls.ignore_devices, false, settings.controls.sdl_gamepads, settings.controls.known_pads);
#ifdef _WIN32
    ImGui_ImplWin32_Init(window);
#else
    launcher::startMenu(window);
#endif
    ImGui_ImplOpenGL3_Init("#version 130");
    // (im Paket unter data/launcher: das Bild stammt aus dem Spiel und gehört nicht in ein öffentliches Paket oder Repo)
    const Picture backdrop = loadPicture(fs::exists(root / "launcher/assets/background.png", ec) ? root / "launcher/assets/background.png"
                                                                                         : root / "data/launcher/background.png");
    const Picture logo = loadResource(L"LOGO"), loading = loadResource(L"LOADING");
    menu.play = std::getenv("TD3_LAUNCHER_PLAY") != nullptr || (playArg && menu.canPlay); // Prüfhilfe: wie ein Druck auf PLAY

    bool running = true;
    for (int frame = 0; running; ++frame)
    {
#ifdef _WIN32
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
                running = false;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        const bool foreground = GetForegroundWindow() == window;
#else
        if (!launcher::newFrame(window))
            running = false;
        ImGui_ImplOpenGL3_NewFrame();
        const bool foreground = launcher::foreground(window);
#endif
        td3::CabinetInputs inputs;
        controls.update(inputs, foreground, ImGui::GetIO().DeltaTime);
        td3::feed_nav(menu.controls);
        ImGui::NewFrame();
        const ImGuiViewport &view = *ImGui::GetMainViewport();
        if (backdrop.texture)
            drawBackdrop(backdrop, view);
        ImGui::SetNextWindowPos(view.Pos);
        ImGui::SetNextWindowSize(view.Size);
        ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        if (!installing)
            menu.draw(scale, logo.texture, logo.texture ? logo.aspect() : 1.0f);
        ImGui::End();
        if (installing)
        {
            // Wie im MidV Recomp: was geschieht und dass es nur einmal geschieht
            const uint64_t total = progress.total;
            const bool second = progress.stage == 1;
            td3::drawLoading(loading.texture, loading.texture ? loading.aspect() : 1.0f, view.Size.x, view.Size.y,
                             !second ? "Extracting the game files, please wait ..." : total ? "Preparing the disk image, please wait ..." : "Reading the program files, please wait ...",
                             "This happens only once, at the first start.",
                             total ? static_cast<float>(static_cast<double>(progress.done) / static_cast<double>(total)) : -1.0f);
        }
        ImGui::Render();

        RECT client;
        GetClientRect(window, &client);
        glViewport(0, 0, client.right, client.bottom);
        glClearColor(0.09f, 0.10f, 0.12f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (shot && frame == 20)
        {
            saveShot(shot, client.right, client.bottom);
            running = false;
        }
#ifdef _WIN32
        SwapBuffers(dc);
#else
        launcher::show(window);
#endif

        if (installing && installed.exchange(false))
        {
            installer.join();
            installing = false;
            checkFiles();
            menu.play = installError.empty() && menu.canPlay;
        }
        if (!installing && launcher::roomTick(settings))
            menu.play = true;
        if (menu.play && (!fs::exists(data / "game", ec) || !haveProgram()))
        {
            menu.play = false;
            installing = true;
            progress.done = progress.total = 0;
            progress.stage = 0;
            installer = std::thread([&] {
                install();
                installed = true;
            });
        }
        if (menu.play && running)
        {
            menu.play = false;
            if (menu.save())
            {
                controls.ffb_stop(); // das Spiel braucht das Lenkrad für sich
                hub.shutdown();
                if (startGame(data, game))
                    running = false;
                else
                {
                    menu.status = "The game could not be started.";
                    hub.init(window, settings.controls.ignore_devices, false, settings.controls.sdl_gamepads, settings.controls.known_pads);
                }
            }
        }
        if (menu.quit)
            running = false;
        Sleep(8);
    }
    progress.cancel = true;
    if (installer.joinable())
        installer.join();
    if (menu.dirty && !shot)
        menu.save();

    controls.ffb_stop();
    hub.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
#ifdef _WIN32
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(gl);
    ReleaseDC(window, dc);
    DestroyWindow(window);
#else
    launcher::closeWindow(window);
#endif
    // Das Spiel eines öffentlichen Raums läuft über die Leitung dieses Programms: unsichtbar bleiben, bis es endet
#ifdef _WIN32
    while (g_game)
    {
        const HANDLE ended = std::exchange(g_game, nullptr);
        DWORD code = 0;
        WaitForSingleObject(ended, INFINITE);
        GetExitCodeProcess(ended, &code);
        CloseHandle(ended);
        if (code == static_cast<DWORD>(td3::kRestartCode)) // "Restart game" im Menü des Spiels
            startGame(data, game);
    }
#else
    launcher::waitForGame();
#endif
    launcher::roomEnd();
    return 0;
}

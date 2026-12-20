// Launcher: zeigt die Einstellungen (src/td3_menu.cpp), speichert sie und startet das Spiel.
// Fenster und Aufbau wie beim MidV Recomp Launcher. Der Launcher liegt im Projektordner, alle Pfade gehen von dort aus.
// Im Release-Paket liegt das Spiel als "Thrill Drive 3.exe" daneben und der Ordner work heißt data.
#include "disc.h"
#include "readout.h"
#include "td3_menu.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_WINDOWS_UTF8
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <GL/gl.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace fs = std::filesystem;

namespace
{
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

    bool startGame(const fs::path &data, const fs::path &game)
    {
        const fs::path folder = data / "elf";
        std::error_code ec;
        fs::create_directories(data / "save", ec);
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
        CloseHandle(process.hProcess);
        return true;
    }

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

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    ImGui_ImplWin32_EnableDpiAwareness();
    wchar_t own[MAX_PATH * 4]{};
    GetModuleFileNameW(nullptr, own, static_cast<DWORD>(std::size(own)));
    const fs::path root = fs::path(own).parent_path();
    std::error_code ec;
    fs::current_path(root, ec);
    fs::path game = root / "Thrill Drive 3.exe";
    const bool release = fs::exists(game, ec);
    if (!release)
        game = root / "tools/ext/PS2Recomp/out/ninja/ps2xRuntime/ps2EntryRunner.exe";
    const fs::path data = root / (release ? "data" : "work");
    fs::create_directories(data / "elf" / "iop", ec);
    if (release)
    {
        fs::create_directories(root / "roms", ec);
        importProgramFiles(root / "roms", data / "elf", true);
    }
    fs::path disk = findDisk(root / "roms");
    td3::MachineFiles machine;
    const fs::path elf = data / "elf", emulator = root / "emulator";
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
    td3::InputHub hub;
    td3::Controls controls(settings, hub);
    td3::Menu menu(settings, "thrilldrive3.ini", hub, controls);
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

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, L"GLFW_ICON");
    wc.lpszClassName = L"ThrillDrive3Launcher";
    RegisterClassW(&wc);
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    RECT r{0, 0, static_cast<LONG>(1120 * scale), static_cast<LONG>(760 * scale)};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    const char *shot = std::getenv("TD3_LAUNCHER_SHOT");
    if (const char *page = std::getenv("TD3_LAUNCHER_PAGE"))
        menu.page = static_cast<td3::Menu::Page>(std::clamp(std::atoi(page), 0, static_cast<int>(td3::Menu::PageCount) - 1));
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

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    if (fs::exists("C:/Windows/Fonts/segoeui.ttf", ec))
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/segoeui.ttf", 16.0f * scale);
    td3::applyMenuStyle(scale);
    menu.controls.window = window;
    if (const char *tab = std::getenv("TD3_LAUNCHER_TAB"))
        menu.controls.tab = std::atoi(tab);
    hub.init(window, settings.controls.ignore_devices, false, settings.controls.sdl_gamepads);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplOpenGL3_Init("#version 130");
    const Picture backdrop = loadPicture(root / "launcher/assets/background.png");
    const Picture logo = loadResource(L"LOGO"), loading = loadResource(L"LOADING");
    menu.play = std::getenv("TD3_LAUNCHER_PLAY") != nullptr; // Prüfhilfe: wie ein Druck auf PLAY

    bool running = true;
    for (int frame = 0; running; ++frame)
    {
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
        td3::CabinetInputs inputs;
        controls.update(inputs, GetForegroundWindow() == window, ImGui::GetIO().DeltaTime);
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
        SwapBuffers(dc);

        if (installing && installed.exchange(false))
        {
            installer.join();
            installing = false;
            checkFiles();
            menu.play = installError.empty() && menu.canPlay;
        }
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
                    hub.init(window, settings.controls.ignore_devices, false, settings.controls.sdl_gamepads);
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
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(gl);
    ReleaseDC(window, dc);
    DestroyWindow(window);
    return 0;
}

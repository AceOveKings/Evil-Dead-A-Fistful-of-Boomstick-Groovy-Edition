// One-way frontend handoff to the separately installed Regeneration runtime.
#include "frontend_settings.h"
#include "game_switch.h"
#include "cast_effects.h"
#include "game_audio_options.h"
#include "game_window.h"
#include <atomic>
#include <chrono>
#include <future>
#include <cwchar>
#include <string>

namespace {
using std::wstring;
constexpr wchar_t launcher[] = L"\\Evil Dead Launcher.exe";

bool file(const wstring &path) {
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool installed(const wstring &path) {
    return file(path+launcher) && file(path+L"\\build\\regeneration.exe") &&
           file(path+L"\\recomp\\disc.json") && file(path+L"\\game\\Default.xbe") &&
           file(path+L"\\game\\data\\levels\\frontend\\frontend.pak") &&
           file(path+L"\\build\\cast-v1");
}

wstring findRegeneration() {
    wchar_t path[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"BOOMSTICK_REGEN_HOME",path,MAX_PATH);
    if (n) return n<MAX_PATH && installed(path) ? path : L"";
    n=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!n || n>=MAX_PATH) return {};
    wstring folder(path);
    // Prefer a sibling install. The development workspace has an extra
    // "Evil Dead Launcher" directory between the games.
    folder.resize(folder.find_last_of(L'\\'));
    folder.resize(folder.find_last_of(L'\\'));
    if (!_wcsicmp(folder.c_str()+folder.find_last_of(L'\\')+1,L"Data"))
        folder.resize(folder.find_last_of(L'\\')); // RecompLauncher uses Data\bin.
    for (int i=0; i<3; ++i) {
        wstring target=folder+L"\\Regeneration";
        if (installed(target)) return target;
        auto cut=folder.find_last_of(L'\\');
        if (cut==wstring::npos) break;
        auto name=folder.substr(cut+1);
        if (_wcsicmp(name.c_str(),L"Evil Dead Launcher") && _wcsicmp(name.c_str(),L"recompdata")) break;
        folder.resize(cut);
    }
    return {};
}

// The guest publishes one request. Only the presentation thread polls it.
// Keep the source alive until the destination acknowledges its first menu.
struct Handoff {
    HANDLE process=nullptr, ready=nullptr, reveal=nullptr, shown=nullptr, cancel=nullptr;
    std::future<HANDLE> launch;
    ULONGLONG selected=0, started=0;
    float effectsVolume=0;
    bool sent=false;
    void close() {
        for (HANDLE h : {process,ready,reveal,shown,cancel}) if (h) CloseHandle(h);
        *this={};
    }
};
Handoff session;
std::atomic<bool> pending{false};
std::atomic<ULONGLONG> failedUntil{0};

HANDLE event(const wstring &prefix,const wchar_t *kind) {
    HANDLE h=CreateEventW(nullptr,TRUE,FALSE,(prefix+kind).c_str());
    if (h && GetLastError()==ERROR_ALREADY_EXISTS) { CloseHandle(h); return nullptr; }
    return h;
}

// The destination is a child of its launcher, not of the foreground game.
// Transfer focus permission only to the window awaiting this exact switch.
BOOL CALLBACK allowDestination(HWND window,LPARAM) {
    if (GetPropW(window,L"GroovyEdition.CastFrom")!=reinterpret_cast<HANDLE>(UINT_PTR(GetCurrentProcessId())))
        return TRUE;
    DWORD pid=0;
    if (GetWindowThreadProcessId(window,&pid)) AllowSetForegroundWindow(pid);
    return FALSE;
}

void failed() {
    if (session.cancel) SetEvent(session.cancel);
    session.close();
    failedUntil=GetTickCount64()+4500;
    pending=false;
}
}

extern "C" int recomp_can_cast_regeneration() { return !findRegeneration().empty(); }
extern "C" int recomp_cast_pending() { return pending.load(); }
extern "C" int recomp_cast_failed() { return GetTickCount64()<failedUntil.load(); }

void game_switch_begin(float effectsVolume) {
    if (pending) return;
    session.selected=GetTickCount64();
    auto home=findRegeneration();
    if (home.empty()) return failed();
    const auto id=std::to_wstring(GetCurrentProcessId());
    const auto prefix=L"Local\\GroovyEdition.Cast."+id+L".";
    session.ready=event(prefix,L"Ready");
    session.reveal=event(prefix,L"Reveal");
    session.shown=event(prefix,L"Shown");
    session.cancel=event(prefix,L"Cancel");
    if (!session.ready || !session.reveal || !session.shown || !session.cancel) return failed();
    const auto exe=home+launcher;
    auto cmd=L"\""+exe+L"\" --from-boomstick "+id;
    // Starting a separate Windows process can stall the guest for several
    // frames. Keep the menu animating while Windows opens the launcher.
    try {
        session.launch=std::async(std::launch::async,[home,exe,cmd]() mutable -> HANDLE {
            STARTUPINFOW startup{};
            startup.cb=sizeof startup;
            PROCESS_INFORMATION child{};
            if (!CreateProcessW(exe.c_str(),&cmd[0],nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                                nullptr,home.c_str(),&startup,&child)) return nullptr;
            CloseHandle(child.hThread);
            return child.hProcess;
        });
    } catch (const std::system_error &) {
        return failed();
    }
    session.effectsVolume=effectsVolume;
    failedUntil=0;
    pending=true;
}

GameSwitchFrame game_switch_frame(uint32_t *pixels,int width,int height) {
    if (!pending) return {};
    auto &s=session;
    const auto light=miscast::selectionLight(GetTickCount64()-s.selected);
    if (s.launch.valid()) {
        if (s.launch.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
            return {light};
        s.process=s.launch.get();
        if (!s.process) {
            failed();
            return {};
        }
        // Time the bolts and the reveal from playback, independently of
        // how much of the initial dim has already happened.
        game_audio_cast_regeneration(s.effectsVolume);
        s.started=GetTickCount64();
    }
    if (!s.process) return {0,0}; // WM_CLOSE already posted
    const auto elapsed=GetTickCount64()-s.started;
    if (WaitForSingleObject(s.process,0)!=WAIT_TIMEOUT || elapsed>=45000) {
        failed();
        return {};
    }
    if (s.sent) {
        if (WaitForSingleObject(s.shown,0)==WAIT_OBJECT_0) {
            s.close();
            recomp_quit_to_desktop();
        }
        return {0,0};
    }
    const unsigned ms=unsigned(elapsed);
    miscast::draw(pixels,width,height,ms);
    const bool ready=ms>=miscast::durationMs-miscast::fadeMs &&
                     WaitForSingleObject(s.ready,0)==WAIT_OBJECT_0;
    if (!ready || ms<miscast::durationMs) {
        const auto gain=miscast::sceneGain(ms,ready);
        return {std::min(light,gain),gain,ms>=miscast::durationMs};
    }
    if (GetForegroundWindow()==recomp_game_window()) EnumWindows(allowDestination,0);
    s.sent=true;
    SetEvent(s.reveal);
    return {0,0};
}

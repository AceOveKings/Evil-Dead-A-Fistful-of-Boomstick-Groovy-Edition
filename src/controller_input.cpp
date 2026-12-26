#include "controller_reports.h"
#ifndef ED_LAUNCHER_PAD
#include "controller_rumble.h"
#endif
extern "C" {
#include <hidsdi.h>
}
#include <atomic>
#include <string>
#include <vector>

#ifdef ED_LAUNCHER_PAD
#include "pad_art.h"
#define PAD_EXPORT __declspec(dllexport)
extern "C" PAD_EXPORT int ed_face_pixels(uint32_t *pixels,int id,int side) {
    if (!pixels || id<0 || id>3 || side!=pad_art::side) return 0;
    pad_art::face(pixels,id);
    return 1;
}
#else
#define PAD_EXPORT
#endif

namespace {
using namespace controllers;
constexpr int xinputSlots=4, sonySlots=4;
std::atomic<int> activeKind{PAD_NONE},rumbleSlot{-1};
SRWLOCK lock=SRWLOCK_INIT;

// Read-only shared handle, independent of optional motor output. Each
// OVERLAPPED and its buffer stay at a fixed address until the read finishes.
struct Sony {
    HANDLE handle=INVALID_HANDLE_VALUE;
    OVERLAPPED io{};
    BYTE data[1024]{};
    DWORD reportBytes=0,outputBytes=0;
    std::wstring path;
    bool pending=false;
    int kind=PAD_NONE;
    void close() {
        if (handle==INVALID_HANDLE_VALUE) return;
        if (pending) {
            CancelIoEx(handle,&io);
            DWORD ignored;
            GetOverlappedResult(handle,&io,&ignored,TRUE);
        }
        CloseHandle(handle);
        CloseHandle(io.hEvent);
        handle=INVALID_HANDLE_VALUE;
        io={}; path.clear(); pending=false; kind=PAD_NONE;
    }
    bool open(const wchar_t *name,int type) {
        handle=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                           OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if (handle==INVALID_HANDLE_VALUE) return false;
        // Request exactly one input report. The max report size depends on
        // the transport, even with the same product ID and short BT reports.
        PHIDP_PREPARSED_DATA descriptor=nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(handle,&descriptor)) {
            if (HidP_GetCaps(descriptor,&caps)!=HIDP_STATUS_SUCCESS) caps.InputReportByteLength=0;
            HidD_FreePreparsedData(descriptor);
        }
        reportBytes=caps.InputReportByteLength;
        outputBytes=caps.OutputReportByteLength;
        if (reportBytes<10 || reportBytes>sizeof data) {
            CloseHandle(handle); handle=INVALID_HANDLE_VALUE; return false;
        }
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!io.hEvent) { CloseHandle(handle); handle=INVALID_HANDLE_VALUE; return false; }
        path=name; kind=type;
        return true;
    }
    bool poll(Device &out) {
        for (int n=0;n<64;n++) {
            DWORD size=0;
            if (pending) {
                if (!GetOverlappedResult(handle,&io,&size,FALSE)) {
                    if (GetLastError()==ERROR_IO_INCOMPLETE) return true;
                    return false;
                }
                pending=false;
            } else {
                ResetEvent(io.hEvent);
                if (!ReadFile(handle,data,reportBytes,&size,&io)) {
                    pending=GetLastError()==ERROR_IO_PENDING;
                    return pending;
                }
            }
            if (!size) return false;
            if (decode(kind,data,size,out.pad)) out.kind=kind;
        }
        return true;
    }
};
struct Hub {
    Sony pads[sonySlots];
    Device devices[xinputSlots+sonySlots];
    Selection selection;
    ULONGLONG scanAt=0;
    void discover() {
        UINT count=0;
        if (GetRawInputDeviceList(nullptr,&count,sizeof(RAWINPUTDEVICELIST))!=0 || count>4096) return;
        std::vector<RAWINPUTDEVICELIST> list(count+1);
        count=UINT(list.size());
        const UINT size=GetRawInputDeviceList(list.data(),&count,sizeof(RAWINPUTDEVICELIST));
        if (size==UINT(-1) || size>list.size()) return;
        bool seen[sonySlots]{};
        for (UINT i=0;i<size;++i) {
            if (list[i].dwType!=RIM_TYPEHID) continue;
            HANDLE id=list[i].hDevice;
            RID_DEVICE_INFO info{};
            UINT bytes=info.cbSize=sizeof info;
            if (GetRawInputDeviceInfoW(id,RIDI_DEVICEINFO,&info,&bytes)==UINT(-1) ||
                info.hid.usUsagePage!=1 || info.hid.usUsage!=5) continue;
            const int kind=family(info.hid.dwVendorId,info.hid.dwProductId);
            if (!kind) continue;
            wchar_t path[1024]{};
            UINT chars=1024;
            if (GetRawInputDeviceInfoW(id,RIDI_DEVICENAME,path,&chars)==UINT(-1) || !*path) continue;
            int vacant=-1,found=-1;
            for (int j=0;j<sonySlots;j++) {
                if (pads[j].path==path) found=j;
                if (vacant<0 && !pads[j].kind) vacant=j;
            }
            if (found>=0) seen[found]=true;
            else if (vacant>=0 && pads[vacant].open(path,kind)) seen[vacant]=true;
        }
        for (int j=0;j<sonySlots;++j) if (!seen[j] && pads[j].kind) remove(j);
    }
    void remove(int j) {
#ifndef ED_LAUNCHER_PAD
        if (rumbleSlot.load()==xinputSlots+j) {
            rumbleSlot.store(-1);
            ed_rumble_select(-1,PAD_NONE,nullptr,0);
        }
#endif
        pads[j].close();
        devices[xinputSlots+j]={};
    }
    int read(XINPUT_STATE &state) {
        const auto now=GetTickCount64();
        const bool scan=now>=scanAt;
        if (scan) { scanAt=now+1000; discover(); }
        for (int i=0;i<xinputSlots;i++) {
            auto &slot=devices[i];
            if (!scan && !slot.kind) continue;
            XINPUT_STATE xi{};
            if (XInputGetState(i,&xi)==ERROR_SUCCESS) { slot.pad=xi.Gamepad; slot.kind=PAD_XBOX; }
            else slot={};
        }
        for (int i=0;i<sonySlots;i++)
            if (pads[i].kind && !pads[i].poll(devices[xinputSlots+i])) remove(i);
        const int kind=selection.read(devices,xinputSlots+sonySlots,now,state);
#ifndef ED_LAUNCHER_PAD
        const int slot=selection.selected;
        if (slot!=rumbleSlot.load() || kind!=activeKind.load()) {
            const Sony *sony=slot>=xinputSlots?&pads[slot-xinputSlots]:nullptr;
            ed_rumble_select(slot,kind,sony?sony->path.c_str():nullptr,sony?sony->outputBytes:0);
            rumbleSlot.store(slot);
        }
#endif
        activeKind.store(kind);
        return kind;
    }
};
}
extern "C" PAD_EXPORT int ed_poll_pad(XINPUT_STATE *state) {
    XINPUT_STATE probe{};
    if (!state) state=&probe;
    static Hub hub;
    AcquireSRWLockExclusive(&lock);
    int kind=hub.read(*state);
    ReleaseSRWLockExclusive(&lock);
    return kind;
}
extern "C" int ed_pad_family() { return activeKind.load(); }
extern "C" int ed_rumble_slot() { return rumbleSlot.load(); }

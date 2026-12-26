#include "controller_rumble.h"
#include "controller_input.h"
#include <windows.h>
#include <xinput.h>
#include <cstring>

namespace {
struct Motors {
    WORD left=0, right=0;
    bool on() const { return left || right; }
    bool operator==(Motors b) const { return left==b.left && right==b.right; }
};

struct Target {
    unsigned generation=0;
    int slot=-1, kind=PAD_NONE;
    wchar_t path[1024]{};
    unsigned bytes=0;
};

constexpr unsigned maxReport=1024;
constexpr ULONGLONG watchdogMs=400;

// Sony Bluetooth output includes the HIDP DATA/OUTPUT prefix in the CRC,
// but Windows supplies that prefix itself on the air.
void sealBluetooth(BYTE *report) {
    uint32_t crc=0xffffffffu;
    for (int i=-1;i<74;++i) {
        crc^=i<0 ? 0xa2 : report[i];
        for (int j=0;j<8;++j) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    crc=~crc;
    for (int i=0;i<4;++i) report[74+i]=BYTE(crc>>(8*i));
}

// Windows requires the descriptor's maximum write size, even when the
// actual wireless report ends at 78. Leave any padding and all LED,
// microphone, speaker and adaptive trigger controls untouched.
bool motorReport(int kind, unsigned bytes, unsigned sequence, Motors motors, BYTE *report) {
    if (bytes>maxReport) return false;
    const bool wireless=bytes>=78;
    const unsigned start=wireless?3:1;
    const BYTE weak=BYTE(motors.right>>8), strong=BYTE(motors.left>>8);
    std::memset(report,0,bytes);
    if (kind==PAD_DS4 && bytes>=32) {
        report[0]=wireless?0x11:0x05;
        if (wireless) report[1]=0xc4;
        report[start]=1;
        report[start+3]=weak;
        report[start+4]=strong;
    } else if (kind==PAD_DUALSENSE && bytes>=48) {
        report[0]=wireless?0x31:0x02;
        if (wireless) {
            report[1]=BYTE((sequence&15)<<4);
            report[2]=0x10;
        }
        report[start]=0x03; // Select compatible two-motor vibration on all firmware.
        report[start+2]=weak;
        report[start+3]=strong;
    } else return false;
    if (wireless) sealBluetooth(report);
    return true;
}

// Only the worker owns this handle. Failed writes never tear down input.
struct Output {
    Target pad;
    HANDLE file=INVALID_HANDLE_VALUE;
    unsigned sequence=0;
    void close() {
        if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
        file=INVALID_HANDLE_VALUE;
        sequence=0;
    }
    bool send(Motors m) {
        if (pad.kind==PAD_XBOX) {
            XINPUT_VIBRATION v{m.left,m.right};
            return XInputSetState(pad.slot,&v)==ERROR_SUCCESS;
        }
        BYTE data[maxReport];
        if (!motorReport(pad.kind,pad.bytes,sequence++,m,data)) return false;
        if (file==INVALID_HANDLE_VALUE) {
            file=CreateFileW(pad.path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                             nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
            if (file==INVALID_HANDLE_VALUE) return false;
        }
        // This handle has only one outstanding request, so it can be
        // waited on directly. Drain cancellation before reusing the stack.
        OVERLAPPED io{};
        DWORD written=0;
        BOOL ok=WriteFile(file,data,pad.bytes,&written,&io);
        if (!ok && GetLastError()==ERROR_IO_PENDING) {
            if (WaitForSingleObject(file,75)!=WAIT_OBJECT_0) CancelIoEx(file,&io);
            ok=GetOverlappedResult(file,&io,&written,TRUE);
        }
        if (!ok || written!=pad.bytes) { close(); return false; }
        return true;
    }
};

SRWLOCK guard=SRWLOCK_INIT;
CONDITION_VARIABLE changed=CONDITION_VARIABLE_INIT;
HANDLE worker=nullptr;
Target target;
Motors request;
unsigned blocks=0;
ULONGLONG deadline=0;
bool exiting=false;

// The game refreshes motor values every frame. Keep just the newest sample,
// refresh held wireless effects, and cut power if the producer stalls.
DWORD WINAPI run(void *) {
    Output out;
    Motors sent;
    ULONGLONG refresh=0, retry=0;
    unsigned stopFailures=0;
    AcquireSRWLockExclusive(&guard);
    for (;;) {
        if (exiting || out.pad.generation!=target.generation) {
            const bool done=exiting;
            const Target next=target;
            ReleaseSRWLockExclusive(&guard);
            if (sent.on()) out.send({});
            out.close();
            if (done) return 0;
            out.pad=next;
            sent={};
            stopFailures=0;
            retry=0;
            AcquireSRWLockExclusive(&guard);
            continue;
        }
        const auto now=GetTickCount64();
        if (now>=deadline) request={};
        const Motors m=request;
        const bool repeat=m.on() && out.pad.bytes>=78;
        if ((!(m==sent) || (repeat && now>=refresh)) && now>=retry) {
            ReleaseSRWLockExclusive(&guard);
            const bool ok=out.send(m);
            AcquireSRWLockExclusive(&guard);
            if (ok) {
                sent=m;
                stopFailures=0;
                refresh=GetTickCount64()+200;
                retry=0;
            } else {
                // A lost write may still have reached the device. Keep a
                // stop pending, but do not hammer a disconnected pad.
                if (m.on()) {
                    sent=m;
                    stopFailures=0;
                } else if (++stopFailures>=3) {
                    sent={};
                }
                retry=GetTickCount64()+150;
                refresh=retry;
            }
            continue;
        }
        ULONGLONG wake=m.on()?deadline:0;
        if (repeat && refresh<wake) wake=refresh;
        if (retry>now && !(m==sent)) wake=retry;
        SleepConditionVariableSRW(&changed,&guard,wake?DWORD(wake-now):INFINITE,0);
    }
}
}

extern "C" void ed_rumble_select(int slot,int kind,const wchar_t *path,unsigned bytes) {
    AcquireSRWLockExclusive(&guard);
    ++target.generation;
    target.slot=slot;
    target.kind=kind;
    target.bytes=bytes;
    lstrcpynW(target.path,path?path:L"",1024);
    request={};
    WakeConditionVariable(&changed);
    ReleaseSRWLockExclusive(&guard);
}

extern "C" void ed_rumble_set(uint16_t left,uint16_t right) {
    AcquireSRWLockExclusive(&guard);
    if (!exiting && !blocks && target.slot>=0) {
        const Motors next{left,right};
        if (next.on()) {
            deadline=GetTickCount64()+watchdogMs;
            if (!worker) worker=CreateThread(nullptr,0,run,nullptr,0,nullptr);
        }
        if (!(request==next)) {
            request=next;
            WakeConditionVariable(&changed);
        }
    }
    ReleaseSRWLockExclusive(&guard);
}

extern "C" void ed_rumble_block(unsigned reason,int blocked) {
    AcquireSRWLockExclusive(&guard);
    if (blocked) blocks|=reason;
    else blocks&=~reason;
    if (blocks && request.on()) {
        request={};
        WakeConditionVariable(&changed);
    }
    ReleaseSRWLockExclusive(&guard);
}

extern "C" void ed_rumble_shutdown() {
    AcquireSRWLockExclusive(&guard);
    HANDLE thread=worker;
    worker=nullptr;
    exiting=true;
    WakeConditionVariable(&changed);
    ReleaseSRWLockExclusive(&guard);
    if (thread) {
        WaitForSingleObject(thread,300);
        CloseHandle(thread);
    }
}

// Exercise the shipping worker and reports with recording devices. Neither
// XInput nor a physical HID device is opened by this test.
#include <windows.h>
#include <xinput.h>
#include <cstdio>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <chrono>
#include <atomic>
#include <string>
#include <vector>
#include <cstdlib>

#define check(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d failed: %s\n",__LINE__,#expr); std::abort(); } } while(0)

namespace {
struct Command {
    int slot;
    WORD left, right;
    std::vector<BYTE> data;
};
std::mutex mutex;
std::condition_variable ready;
std::deque<Command> logbook;
std::atomic<unsigned> opens{};
void record(Command c) {
    std::lock_guard<std::mutex> lock(mutex);
    logbook.push_back(c);
    ready.notify_one();
}
Command receive() {
    std::unique_lock<std::mutex> lock(mutex);
    check(ready.wait_for(lock,std::chrono::seconds(2),[]{return !logbook.empty();}));
    Command c=logbook.front();
    logbook.pop_front();
    return c;
}
void quiet() {
    std::unique_lock<std::mutex> lock(mutex);
    check(!ready.wait_for(lock,std::chrono::milliseconds(45),[]{return !logbook.empty();}));
}
DWORD fakeXbox(DWORD slot,XINPUT_VIBRATION *v) {
    record({int(slot),v->wLeftMotorSpeed,v->wRightMotorSpeed,{}});
    return ERROR_SUCCESS;
}
HANDLE fakeOpen(LPCWSTR path,DWORD mode,DWORD share,void *,DWORD creation,DWORD flags,HANDLE) {
    check(mode&GENERIC_WRITE);
    check(share==(FILE_SHARE_READ|FILE_SHARE_WRITE));
    check(creation==OPEN_EXISTING && (flags&FILE_FLAG_OVERLAPPED));
    ++opens;
    if (std::wstring(path)==L"denied") return INVALID_HANDLE_VALUE;
    return CreateEventW(nullptr,TRUE,TRUE,nullptr);
}
BOOL fakeWrite(HANDLE h,BYTE *data,DWORD bytes,DWORD *written,OVERLAPPED *) {
    check(h!=INVALID_HANDLE_VALUE);
    record({-1,0,0,std::vector<BYTE>(data,data+bytes)});
    *written=bytes;
    return TRUE;
}
}
#define XInputSetState fakeXbox
#define CreateFileW fakeOpen
#define WriteFile fakeWrite
#include "../src/controller_rumble.cpp"
#undef WriteFile
#undef CreateFileW
#undef XInputSetState

int main() {
    // Expected checksums computed independently over A2 + 74 payload bytes.
    BYTE data[maxReport]{};
    Motors pulse{0xba00,0x3200};
    check(!motorReport(PAD_XBOX,32,0,pulse,data));
    check(!motorReport(PAD_DS4,0,0,pulse,data));
    check(!motorReport(PAD_DUALSENSE,maxReport+1,0,pulse,data));
    check(motorReport(PAD_DS4,547,0,pulse,data));
    check(!std::memcmp(data,"\x11\xc4\x00\x01\x00\x00\x32\xba",8));
    check(!std::memcmp(data+74,"\x93\x0b\xc2\x1e",4));
    for (int i=8;i<547;i++) if (i<74 || i>77) check(!data[i]);
    check(motorReport(PAD_DS4,78,1,{},data));
    check(!std::memcmp(data+74,"\x37\x89\xfe\x89",4));
    check(motorReport(PAD_DUALSENSE,78,15,pulse,data));
    check(!std::memcmp(data,"\x31\xf0\x10\x03\x00\x32\xba",7));
    check(!std::memcmp(data+74,"\x6b\x5f\xc0\xbf",4));
    check(motorReport(PAD_DUALSENSE,78,16,{},data));
    check(data[1]==0 && !std::memcmp(data+74,"\xcc\x64\x2e\x96",4));
    for (unsigned size:{48,63,64}) {
        check(motorReport(PAD_DUALSENSE,size,0,pulse,data));
        check(!std::memcmp(data,"\x02\x03\x00\x32\xba",5));
        for (unsigned i=5;i<size;i++) check(!data[i]);
    }

    ed_rumble_set(65535,65535);
    quiet();
    ed_rumble_select(2,PAD_XBOX,nullptr,0);
    ed_rumble_set(12345,65535);
    auto c=receive();
    check(c.slot==2 && c.left==12345 && c.right==65535);
    for (int i=0;i<100;++i) ed_rumble_set(12345,65535);
    quiet();
    ed_rumble_select(4,PAD_DS4,L"usb",32);
    c=receive();
    check(c.slot==2 && !c.left && !c.right);
    ed_rumble_set(pulse.left,pulse.right);
    c=receive();
    check(c.data.size()==32 && !std::memcmp(c.data.data(),"\x05\x01\x00\x00\x32\xba",6));
    ed_rumble_block(ED_RUMBLE_MENU,1);
    c=receive();
    check(c.data.size()==32 && !c.data[4] && !c.data[5]);
    ed_rumble_block(ED_RUMBLE_FOCUS,1);
    ed_rumble_block(ED_RUMBLE_MENU,0);
    ed_rumble_set(0xff00,0xff00);
    ed_rumble_block(ED_RUMBLE_FOCUS,0);
    quiet();
    ed_rumble_set(0xaa00,0);
    check(receive().data.at(5)==0xaa);
    ed_rumble_select(-1,PAD_NONE,nullptr,0);
    check(receive().data.at(5)==0);
    ed_rumble_select(4,PAD_DUALSENSE,L"wireless",78);
    ed_rumble_set(pulse.left,pulse.right);
    c=receive();
    check(c.data.size()==78 && !std::memcmp(c.data.data()+74,"\xbf\x3f\x02\x47",4));
    ed_rumble_set(0,0);
    c=receive();
    check(c.data.size()==78 && !std::memcmp(c.data.data()+74,"\x65\x90\x12\xea",4));
    ed_rumble_select(1,PAD_XBOX,nullptr,0);
    ed_rumble_set(0,65535);
    check(receive().right==65535);
    c=receive(); // Safety stop on stalled simulation.
    check(c.slot==1 && !c.left && !c.right);
    unsigned before=opens;
    ed_rumble_select(5,PAD_DS4,L"denied",32);
    ed_rumble_set(256,0);
    for (int i=0;i<100 && opens==before;++i) Sleep(5);
    check(opens>before);
    ed_rumble_select(3,PAD_XBOX,nullptr,0);
    ed_rumble_set(128,4096);
    c=receive();
    check(c.slot==3 && c.left==128 && c.right==4096);
    ed_rumble_shutdown();
    c=receive();
    check(c.slot==3 && !c.left && !c.right);
    ed_rumble_set(1,1);
    quiet();
    std::puts("PASS USB, Bluetooth, slot changes, no pad, pause, focus, stall, denied output and shutdown");
}

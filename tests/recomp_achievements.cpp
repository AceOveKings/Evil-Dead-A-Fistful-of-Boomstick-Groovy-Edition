// Integration test. Use an isolated, in-process Windows pipe and a temporary
// profile, even if the parent was started by a real launcher.
#include "achievements.h"
#include "story_progress.h"
#include "cJSON.h"
#include <windows.h>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

extern "C" int story_plus_available() { return 1; }
extern "C" int story_museum_active() { return 0; }
extern "C" int boss_rush_clear(unsigned) { return 0; }
extern "C" int story_campaign_finished() { return 0; }
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)

using Json=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
static std::string field(const cJSON *obj,const char *key) {
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,key));
    return s ? s : "";
}

int main(int argc,char **argv) {
    using namespace achievements;
    if (argc==1) {
        for (unsigned i=0;i<count;++i)
            std::printf("%u\t%ls\t%ls\n",i+1,entry(i).title.c_str(),entry(i).description.c_str());
        return 0;
    }
    std::ifstream file(argv[1]);
    std::string raw{std::istreambuf_iterator<char>(file),{}};
    Json list(cJSON_Parse(raw.c_str()),cJSON_Delete);
    CHECK(field(list.get(),"source")=="events" && field(list.get(),"console")=="xbox");
    auto *goals=cJSON_GetObjectItemCaseSensitive(list.get(),"achievements");
    CHECK(cJSON_GetArraySize(goals)==count);
    for (unsigned i=0;i<count;++i) {
        auto *g=cJSON_GetArrayItem(goals,i);
        CHECK(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(g,"id"))==i+1);
        const int points=(int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(g,"points"));
        CHECK(points==5 || points==10 || points==25 || points==50);
        CHECK((field(g,"type")=="win")==(i==8));
        if (i==76) { CHECK(raw.find("Crystal Lake")==std::string::npos); continue; }
        auto title=field(g,"title"),desc=field(g,"description");
        CHECK(entry(i).title==std::wstring(title.begin(),title.end()));
        CHECK(entry(i).description==std::wstring(desc.begin(),desc.end()));
    }

    auto channel="Boomstick-test-"+std::to_string(GetCurrentProcessId());
    auto pipe=CreateNamedPipeA(("\\\\.\\pipe\\"+channel).c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,1,65536,65536,0,nullptr);
    CHECK(pipe!=INVALID_HANDLE_VALUE);
    CHECK(!_putenv_s("RL_SESSION",channel.c_str()));
    wchar_t path[MAX_PATH],dir[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH,path) && GetTempFileNameW(path,L"bsa",0,dir));
    CHECK(DeleteFileW(dir) && CreateDirectoryW(dir,nullptr));
    auto ini=std::wstring(dir)+L"\\EvilDead-Achievements.ini";
    CHECK(WritePrivateProfileStringW(L"Unlocked",L"1",L"1",ini.c_str()));
    achievements_init(dir);
    CHECK(unlocked().count()==1 && notification(1)==-1);
    DWORD n=0;
    const char quiet[]="{\"t\":\"quiet\"}\n";
    CHECK(WriteFile(pipe,quiet,sizeof(quiet)-1,&n,nullptr));
    achievements_frame();
    achievements_level_begin();
    achievements_save_loaded();
    uint32_t weapons[27]={}, spells[12]={};
    achievements_sample("EDMAP1.BIN",100,1600,50,weapons,spells);
    CHECK(unlocked().test(12) && notification(2)==firstCostumeNotice+ASH_S_MART);
    // First live clear of a previously earned chapter and a new chapter.
    achievements_campaign_clear("EDMAP1.BIN");
    achievements_campaign_clear("EDMAP2.BIN");
    CHECK(notification(4000000003ull)==-1);
    achievements_level_begin();
    achievements_sample("EDMAP2.BIN",100,1600,50,weapons,spells);
    // Start fresh and earn the inventory goals through play.
    achievements_level_begin();
    achievements_sample("EDMAP1.BIN",100,800,50,weapons,spells);
    for (auto &v:weapons) v=1;
    for (auto &v:spells) v=1;
    const char *maps[]={"EDMAP1.BIN","EDMAP2.BIN","EDMAP3.BIN","BOSS1.BIN","EDMAP4.BIN",
        "EDMAP5.BIN","BOSS2.BIN","EDMAP6.BIN","BOSS3.BIN"};
    for (auto map:maps) {
        achievements_level_begin();
        achievements_frame();
        achievements_sample(map,100,1600,200,weapons,spells);
        achievements_campaign_clear(map);
    }
    CHECK(notification(4000000004ull)>=firstCostumeNotice); // launcher only replaces achievement toasts
    for (int area=0;area<6;++area) for (int stage=0;stage<5;++stage)
        achievements_arcade_clear(area,stage,1001,1000);
    achievements_crystal_lake_clear();
    achievements_boss_rush_clear(55000,1);
    achievements_survival(250,900);
    CHECK(unlocked().all());
    achievements_level_begin();
    achievements_mark_assisted();
    achievements_mark_assisted();
    achievements_survival(250,900);
    achievements_frame();
    std::string buffer;
    char part[4096];
    while (PeekNamedPipe(pipe,nullptr,0,nullptr,&n,nullptr) && n) {
        CHECK(ReadFile(pipe,part,sizeof(part),&n,nullptr) && n);
        buffer.append(part,n);
    }
    achievements_shutdown();
    CloseHandle(pipe);
    CHECK(DeleteFileW(ini.c_str()) && RemoveDirectoryW(dir));

    std::bitset<count> earlier,live;
    int hello=0,saves=0,casual=0;
    for (size_t at=0,end;at<buffer.size();at=end+1) {
        end=buffer.find('\n',at);
        CHECK(end!=std::string::npos);
        Json msg(cJSON_Parse(buffer.substr(at,end-at).c_str()),cJSON_Delete);
        auto *m=msg.get();
        const auto t=field(m,"t");
        if (t=="hello") {
            CHECK(at==0 && field(m,"game")==field(list.get(),"game"));
            CHECK(cJSON_IsFalse(cJSON_GetObjectItem(m,"memory")));
            ++hello;
        } else if (t=="save_loaded") ++saves;
        else if (t=="casual") { CHECK(field(m,"reason")=="cheats"); ++casual; }
        else {
            CHECK(t=="event" && hello && !casual);
            auto event=field(m,"name");
            unsigned i=0;
            while (i<count && field(cJSON_GetArrayItem(goals,i),"event")!=event) ++i;
            CHECK(i<count);
            auto &seen=cJSON_IsTrue(cJSON_GetObjectItem(m,"earlier")) ? earlier : live;
            CHECK(!seen.test(i));
            seen.set(i);
        }
    }
    CHECK(hello==1 && saves==1 && casual==1);
    CHECK(earlier.count()==2 && earlier.test(0) && earlier.test(12));
    CHECK(live.all());
    std::puts("PASS all 86 events, imported progress, saves, replay, quiet toasts and cheats");
}

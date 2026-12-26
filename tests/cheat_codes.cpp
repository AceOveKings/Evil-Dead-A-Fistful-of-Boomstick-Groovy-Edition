#include "cheat_codes.h"
#include <cstdio>
#define CHECK(c) do { if (!(c)) {std::fprintf(stderr,"Line %d: %s\n",__LINE__,#c);return 1;} } while (0)
int main() {
    using namespace codes;
    Menu m;
    CHECK(m.move(0,1)==CODE_SILENT);
    CHECK(m.row==-1 && !m.active && m.lines()==1);
    CHECK(m.accept()==CODE_ACCEPT && m.erase()==CODE_SILENT);
    CHECK(m.move(1,0)==CODE_CURSOR && m.accept()==CODE_LETTER && m.word=="B");
    m.key=26;
    CHECK(m.accept()==CODE_BACK && m.word.empty());
    for(int i=0;i<8;++i) CHECK(m.type('Q')==CODE_LETTER);
    CHECK(m.type('Q')==CODE_SILENT && m.submit()==CODE_BACK);
    CHECK(m.bad && !m.active && m.known==0);
    m.back();
    unsigned all=0;
    for(int i=0;i<count;++i) {
        CHECK(tips[i].flag && !(all&tips[i].flag));
        all|=tips[i].flag;
        CHECK(cheat_gameplay(tips[i].flag)==(i!=3 && i!=4));
        m.read(); m.tip=i; m.accept();
        CHECK(m.view==View::entry && m.slip==i);
        for(auto c=tips[i].word;*c;++c) CHECK(m.type(*c)==CODE_LETTER);
        CHECK(m.submit()==CODE_ACCEPT);
        CHECK(!m.bad && m.unlocked(i) && !m.on(i) && m.row==i && m.view==View::list);
        CHECK(m.accept()==CODE_ACTIVATE && m.on(i));
        CHECK(m.move(1,0)==CODE_SILENT && m.move(-1,0)==CODE_BACK && !m.active);
        CHECK(m.move(1,0)==CODE_ACTIVATE && m.accept()==CODE_BACK && !m.active);
    }
    CHECK(m.known==valid && !cheat_gameplay(CHEAT_HEADS|CHEAT_BLOOD));
    CHECK(cheat_gameplay(CHEAT_VISUAL|CHEAT_FUEL));
    for(auto c:std::string("NECKTIE")) m.type(c);
    m.submit(); CHECK(m.row==5 && !m.active);
    m.read(); m.move(1,0); CHECK(m.tip==0);
    CHECK(m.back() && !m.back());
    for(unsigned i=0;i<=35;++i) {
        const bool fuel=i==23 || i==24;
        CHECK(cheat_free_ammo(CHEAT_FUEL,i)==fuel);
        CHECK(cheat_free_ammo(CHEAT_AMMO,i)==!fuel);
        CHECK(!cheat_free_ammo(CHEAT_RIPCORD,i));
        CHECK(cheat_free_ammo(all,i));
    }
    CHECK(cheat_player_hit(CHEAT_FUEL,4,15,200)==15);
    CHECK(cheat_player_hit(CHEAT_RIPCORD,4,15,200)==30);
    CHECK(cheat_player_hit(CHEAT_RIPCORD,56,15,200)==30);
    CHECK(cheat_player_hit(CHEAT_RIPCORD,1,15,200)==15);
    CHECK(cheat_player_hit(CHEAT_VISUAL,4,15,200)==15);
    CHECK(cheat_player_hit(all,4,15,200)==200);
    CHECK(!cheat_player_hit(all,4,0,200));
    // BGRA joint weights are consumed in reverse order by the skin shader.
    float v[3][4]={{.6f,11.f,.25f},{-81,-84,-51},{0.f,0.f,1.f}};
    cheat_head_vertex(v);
    CHECK(v[0][0]>1.f && v[0][1]>11.f);
    v[0][1]=5.f;
    cheat_head_vertex(v);
    CHECK(v[0][1]==5.f);
    return 0;
}

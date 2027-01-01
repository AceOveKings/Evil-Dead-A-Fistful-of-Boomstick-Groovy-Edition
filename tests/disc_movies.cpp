#include "disc_movies.h"
#include "movie_layout.h"
#include <string>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Movie route failed at line %d\n", __LINE__); return 1; } } while (0)

int main() {
    // Holding Enter to skip must not also open Continue when the menu
    // remaps that key to A. A new press after release is immediately usable.
    unsigned held=movieStart;
    for (unsigned down : {movieStart,movieStart,movieAccept,movieAccept})
        CHECK((held=movie_skip_held(held,down))==down);
    held=movie_skip_held(held,0);
    CHECK(!movie_skip_held(held,movieAccept));
    CHECK(movie_skip_held(movieBack,movieBack|movieAccept)==movieBack);
    CHECK(movie_skip_held(movieAccept,movieBack)==0);

    // A 640x480 anamorphic movie uses the entire widescreen output. Only
    // genuine 4:3 material needs side bars or a centered vertical crop.
    for (RecompDisplaySize screen : {RecompDisplaySize{1920,1080}, RecompDisplaySize{2560,1440}}) {
        for (int fill : {0,1}) {
            auto layout=movie_layout(640,480,1,fill,screen);
            CHECK(layout.width==640 && layout.height==480);
            CHECK(layout.canvas_w==640 && layout.canvas_h==480);
            CHECK(!layout.source_x && !layout.source_y && !layout.dest_x && !layout.dest_y);
        }
        auto fit=movie_layout(640,480,0,0,screen);
        CHECK(fit.width==640 && fit.height==480 && fit.dest_x==106);
        auto fill=movie_layout(640,480,0,1,screen);
        CHECK(fill.width==640 && fill.height==360 && fill.source_y==60);
    }
    CHECK(disc_movie_volume(nullptr, -300) == -300); // Custom movies
    DiscMovie movie{};
    for (const std::string mode : {"30FPS4x3", "30FPS16x9", "25FPS4x3", "25FPS16x9"}) {
        for (const std::string film : {"THQ", "VIS", "attract", "intro", "mid", "outro", "making"}) {
            const auto path = "D:\\XMV\\" + mode + "\\" + film + ".XMV";
            CHECK(find_disc_movie(path.c_str(), &movie));
            CHECK(movie.name == film);
            const auto expected = film == "making" ? mode.substr(0,5) + "4x3" : mode;
            CHECK(movie.mode == expected);
            CHECK(movie.widescreen == (expected.find("16x9") != std::string::npos));
            CHECK(movie.frontend == (film == "THQ" || film == "VIS" || film == "attract"));
            CHECK(bool(movie.attract) == (film == "attract"));
            CHECK(disc_movie_volume(&movie, 0) == (film == "attract" ? -800 : 0));
            CHECK(disc_movie_volume(&movie, -600) == (film == "attract" ? -1400 : -600));
            CHECK(disc_movie_volume(&movie, -9600) == (film == "attract" ? -10000 : -9600));
            CHECK(disc_movie_volume(&movie, -10000) == -10000);
            for (int duration : {72240, 72271, 72280, 72405})
                CHECK(disc_movie_start_ms(&movie, duration) == (film == "attract" ? 1560 : 0));
            for (int duration : {0, 70000, 71999, 73000, 90000})
                CHECK(disc_movie_start_ms(&movie, duration) == 0);
        }
    }
    CHECK(find_disc_movie("D:\\XMV\\30FPS16X9\\MID.XMV", &movie));
    CHECK(!strcmp(movie.name, "mid") && movie.widescreen && !movie.frontend);
    CHECK(!find_disc_movie("D:\\XMV\\30FPS16X9\\INTRO.XMV.bak", &movie));
    CHECK(!find_disc_movie("D:\\XMV\\30FPS16X9\\UNKNOWN.XMV", &movie));
    CHECK(!find_disc_movie("D:\\OTHER\\MID.XMV", &movie));
    CHECK(!find_disc_movie(nullptr, &movie));
    CHECK(disc_movie_start_ms(nullptr, 72271) == 0);
}

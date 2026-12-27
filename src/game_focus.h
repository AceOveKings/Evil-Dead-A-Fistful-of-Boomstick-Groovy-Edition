#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void game_focus_init(void);
void game_focus_policy(int play_audio_away, int run_game_away);
int game_focus_paused(void);
int game_focus_returned(void);
int game_focus_wait(void);
#ifdef __cplusplus
}
#endif

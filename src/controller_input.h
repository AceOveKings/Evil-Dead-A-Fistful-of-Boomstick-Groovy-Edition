#pragma once
// One player, independent of which physical XInput slot Windows chose.
// The launcher and title use the same mapping and device arbitration.
enum { PAD_NONE, PAD_XBOX, PAD_DS4, PAD_DUALSENSE };
enum { PROMPT_AUTO, PROMPT_XBOX, PROMPT_PS };
#ifdef __cplusplus
extern "C" {
#endif
struct _XINPUT_STATE;
#ifdef ED_LAUNCHER_PAD
__declspec(dllexport)
#endif
int ed_poll_pad(struct _XINPUT_STATE *state);
int ed_rumble_slot(void);
int ed_pad_family(void);
#ifdef __cplusplus
}
#endif

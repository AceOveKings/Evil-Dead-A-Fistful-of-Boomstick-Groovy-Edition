# Performance settings

Start with **1080p and 60 fps**. On a slower GPU or a laptop, try **720p and 60 fps** first. You can change these settings in **Options → Display**.

| If you notice… | Try this |
| --- | --- |
| Slowdowns on crowded streets or around lights | Lower **Resolution** one step. Try **Lighting → Original** under **Options → Display** in the game or **Options → Graphics** in the launcher. |
| High GPU use at 90, 120, or 240 fps | Set **Frame Rate** to **60 fps**. Higher settings use extra frames for smoother camera movement and need more GPU memory. |
| Stutter even on Low | The preset keeps your frame rate and vertical sync settings. Try **60 fps** with **Vertical sync** off and compare the same stretch of gameplay. |
| High GPU use in a small window | Match **Resolution** to the window. Selecting 4K still renders the world at 4K even when the window is smaller. |
| High load when switching to another app | Set **Game Focus** to **Pause when away**. |

For a lighter graphics setup, turn off **Reflections** and **Anti-aliasing**. Try one change at a time in the same spot. The gate near the lumberyard in Dearborn Outskirts is useful for comparing a still view with a slow camera turn.

The **30 fps** option limits how often the game displays a new frame. Campaign gameplay still updates at 60 Hz, so lowering the resolution can help more than reducing the frame rate.

If it still stutters, play through the problem for at least ten seconds, then press **F1** and use **Report a bug**. Do this before restarting the game. Include the chapter, your CPU, and whether you entered through New Game, Chapter Select, or a saved game.

The local report includes the renderer and the latest three seconds of active gameplay. The game log has earlier samples. `game_fps` counts game updates and `present_fps` counts successful Direct3D presentations, including interpolated frames. `slow` counts updates over 25 ms. `max_ms` and `read_ms` give the longest update and the longest frame readback in that interval. Those peaks can occur on different frames.

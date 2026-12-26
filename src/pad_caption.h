#pragma once
#include <stdio.h>
#include <string.h>
#include "controller_input.h"

// The original font contains live face glyphs but also some literal labels.
// Only edit the formatted line on the guest stack, before centering it.
// Dialogue, save names and the imported language bank stay untouched.
static inline void pad_caption(char *line, size_t capacity, int kind)
{
    const int ps=kind>=PAD_DS4;
    const char *share=kind==PAD_DUALSENSE?"Create":"Share";
    const char *text=NULL;
    // The binding menu keeps its rows across a hot swap. Update the name
    // next to the icon as well as the icon itself.
    char caption[64];
    int assign=strncmp(line,"Assign ",7)==0;
    const char *button=line+(assign?7:0);
    if ((*button==0x15 || *button==0x16 || *button=='@') && button[1]==' ') {
        const char *label=NULL;
        if (*button==0x15 && (!strncmp(button+2,"Start",5) || !strncmp(button+2,"Options",7)))
            label=ps?"Options":"Start";
        if (*button==0x16 && (!strncmp(button+2,"Back",4) || !strncmp(button+2,"Share",5) || !strncmp(button+2,"Create",6)))
            label=ps?share:"Back";
        if (*button=='@' && (!strncmp(button+2,"Left click",10) || !strncmp(button+2,"L3",2)))
            label=ps?"L3":"Left click";
        if (*button=='@' && (!strncmp(button+2,"Right click",11) || !strncmp(button+2,"R3",2)))
            label=ps?"R3":"Right click";
        if (label) {
            snprintf(caption,sizeof(caption),"%s%c %s%s",assign?"Assign ":"",*button,label,assign?" to":"");
            text=caption;
        }
    }
    if (ps && !text) {
        if (!strcmp(line,"Press START")) text="Press OPTIONS";
        else if (!strcmp(line,"START")) text="OPTIONS";
        else if (!strcmp(line,"BACK") || !strcmp(line,"SELECT")) text=share;
        else if (!strcmp(line,"Left trigger")) text="L2";
        else if (!strcmp(line,"Right trigger")) text="R2";
        else if (!strcmp(line,"Black button")) text="L1";
        else if (!strcmp(line,"White button")) text="R1";
        else if (!strcmp(line,"Press START button to go back to the game")) text="Press Options to resume";
        else if (!strncmp(line,"Press START button to continue",30)) {
            snprintf(caption,sizeof(caption),"Press Options to continue%.32s",line+30);
            text=caption;
        } else if (!strcmp(line,"Press SELECT to erase") || !strcmp(line,"Press BACK to erase"))
            text=kind==PAD_DUALSENSE?"Press Create to erase":"Press Share to erase";
        else if (!strcmp(line,"Press [ to select or press select button to erase"))
            text=kind==PAD_DUALSENSE?"Press [ to select or Create to erase":"Press [ to select or Share to erase";
        else if (!strcmp(line,"Press the Select button when the Blue icon appears to Use an Inventory Item"))
            text=kind==PAD_DUALSENSE?"Press Create when the blue icon appears to use an inventory item":
                                     "Press Share when the blue icon appears to use an inventory item";
    }
    if (text && strlen(text)<capacity) strcpy(line,text);
}

// The keyboard layer maps Z/X/C/V to A/B/X/Y. Only custom menus also
// alias Enter and Escape, and Pause keeps Enter for Resume.
static inline void keyboard_preset(char *line) {
    // Combat presets change the actions assigned to the virtual Xbox pad.
    // Its physical remap screen is separate and never remaps the keyboard.
    if (!strcmp(line,"[")) line[0]=1;
    else if (!strcmp(line,"{")) line[0]=2;
    else if (!strcmp(line,"}")) line[0]=3;
    else if (!strcmp(line,"]")) line[0]=4;
    else if (!strcmp(line,"Left trigger")) strcpy(line,"\030");
    else if (!strcmp(line,"Right trigger")) strcpy(line,"\031");
    else if (!strcmp(line,"White button")) strcpy(line,"\013");
    else if (!strcmp(line,"Black button")) strcpy(line,"\014");
}
static inline void keyboard_caption(char *line,size_t capacity) {
    const char *text=NULL;
    if (!strcmp(line,"Press START")) text="Press \016";
    else if (!strcmp(line,"START")) text="\016";
    else if (!strcmp(line,"Press START button to go back to the game")) text="\016 Resume";
    else if (!strcmp(line,"Press SELECT to erase") || !strcmp(line,"Press BACK to erase")) text="\020 Erase";
    else if (!strcmp(line,"Press [ to select or press select button to erase")) text="\001 Select    \020 Erase";
    else if (!strcmp(line,"Press the Select button when the Blue icon appears to Use an Inventory Item"))
        text="Press \020 when the blue icon appears to use an inventory item";
    else if (!strcmp(line,"Press left and right on the directional pad to change page")) text="\007\010 Change page";
    else if (!strcmp(line,"Press left and right on the directional pad to change selection") ||
             !strcmp(line,"Press left and right directional buttons to change selection") ||
             !strcmp(line,"Use left and right directional buttons to change") ||
             !strcmp(line,"Press left and right on the directional pad to change")) text="\007\010 Change selection";
    else if (!strcmp(line,"Press up and down directional buttons to scroll") ||
             !strcmp(line,"Press up and down on the directional pad to scroll")) text="\005\006 Scroll";
    else if (!strcmp(line,"press Directional Buttons to select")) text="\005\006 Choose";
    else if (!strcmp(line,"press [/directional buttons to select")) text="\005\006 Choose    \001 Select";
    else if (!strcmp(line,"Use [ and ] to enter name")) text="Use \001 and \004 to enter name";
    else if (!strcmp(line,"Use the Right thumbstick to control the camera") ||
             !strcmp(line,"Use the right analog stick to control the camera")) text="Use \032 to control the camera";
    else if (!strcmp(line,"Press and Hold the < to target nearest enemy") ||
             !strcmp(line,"Pull and hold the < to target nearest enemy")) text="Hold \030 to target the nearest enemy";
    else if (!strcmp(line,"Press and Hold the ~ to enter Spell Casting Mode") ||
             !strcmp(line,"Pull and hold the ~ to enter Spell Casting Mode")) text="Hold \031 to enter Spell Casting Mode";
    else if (!strcmp(line,"Press the > to change weapons")) text="Press \013 or \014 to change weapons";
    else if (!strcmp(line,"Use the directional pad to select")) text="\005\006 Choose";
    else if (!strncmp(line,"Press START button to continue",30)) {
        // Keep the title's original suffix, including animated dots.
        memmove(line+7,line+18,strlen(line+18)+1);
        line[6]=14;
    }
    if (text && strlen(text)<capacity) strcpy(line,text);
    // Leave button assignments, initials and conversation lines alone.
    if (!strpbrk(line,"[]{}") || (!strstr(line,"Press ") && !strstr(line,"press "))) return;
    for (char *c=line; *c; ++c) {
        if (*c=='[') *c=1;
        else if (*c=='{') *c=2;
        else if (*c=='}') *c=3;
        else if (*c==']') *c=4;
    }
}

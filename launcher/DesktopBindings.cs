using System;
using System.Globalization;
using System.Text;
using System.Windows.Forms;

namespace EvilDead {
// PC1 is shared with src/pc_bindings.h. Each action has three virtual-key
// bytes, encoded as hex so that both profile readers can patch one INI key.
internal sealed class DesktopBindings {
    internal const int Columns=3, GroupSize=13, WheelUp=250, WheelDown=251;
    internal static readonly string[] Labels={
        "Move forward","Move backward","Move left","Move right","Walk",
        "Fire","Lock on","Melee attack","Block",
        "Look up","Look down","Look left","Look right",
        "Talk or inspect","Inventory","Left-hand weapon","Right-hand weapon",
        "Previous weapon / target","Next weapon / target","Map","Spell book",
        "Cast spell","Spell input A","Spell input B","Spell input X","Spell input Y"
    };
    static readonly int[] defaults={
        'W',104,0, 'S',98,0, 'A',100,0, 'D',102,0, 16,0,0,
        1,0,0, 2,0,0, 'F',4,5, 32,6,0, 'I',0,0, 'K',0,0, 'J',0,0, 'L',0,0,
        'E',0,0, 'R',8,0, '1',0,0, '2',0,0, WheelUp,0,0, WheelDown,0,0,
        'M',0,0, 9,0,0, 'Q',51,0, 'Z',0,0, 'X',0,0, 'C',0,0, 'V',0,0
    };
    readonly int[] keys=(int[])defaults.Clone();
    internal bool Original {get{for(int i=0;i<keys.Length;i++)if(keys[i]!=defaults[i])return false;return true;}}
    internal int this[int i] {get{return keys[i];}}
    internal void Reset(){Array.Copy(defaults,keys,defaults.Length);}
    internal string Encode(){
        var s=new StringBuilder("PC1");
        foreach(int key in keys)s.Append(key.ToString("X2",CultureInfo.InvariantCulture));
        return s.ToString();
    }
    internal void Load(string value){
        Reset();
        if(value==null || value.Length!=3+keys.Length*2 || !value.StartsWith("PC1",StringComparison.Ordinal))return;
        var next=new int[keys.Length];
        var used=new bool[256];
        for(int i=0;i<keys.Length;i++){
            int key;
            if(!int.TryParse(value.Substring(3+2*i,2),NumberStyles.HexNumber,CultureInfo.InvariantCulture,out key)
               || !Allowed(i,key) || (key!=0 && used[key]))return;
            used[key]=true;next[i]=key;
        }
        next.CopyTo(keys,0);
    }
    static bool Allowed(int i,int key){
        if(key==0)return i%Columns!=0;
        if(key==WheelUp || key==WheelDown){
            int row=i/Columns;
            return row==5 || row==7 || (row>=13 && row<=20);
        }
        return key==1 || key==2 || (key>=4 && key<=6) || key==8 || key==9 ||
            key==16 || key==17 || key==20 || (key>=32 && key<=40) || key==45 ||
            (key>=48 && key<=57) || (key>=65 && key<=90) || (key>=96 && key<=111) ||
            (key>=114 && key<=123 && key!=122) || (key>=186 && key<=192) ||
            (key>=219 && key<=222) || key==226;
    }
    internal bool Assign(int i,int key,out string message){
        message="";
        if(!Allowed(i,key)){
            message=key==0?"Choose a replacement for the primary binding.":
                key==WheelUp||key==WheelDown?"Use a key or mouse button for this action.":
                "That key is reserved. Choose another input or press Esc to cancel.";
            return false;
        }
        int other=key==0?-1:Array.IndexOf(keys,key);
        if(other>=0 && other!=i){
            if(!Allowed(other,keys[i])){
                message="Already used for "+Labels[other/Columns]+". Choose another key or swap primary bindings.";
                return false;
            }
            keys[other]=keys[i];
            if(other/Columns!=i/Columns)message="Swapped with "+Labels[other/Columns]+".";
        }
        keys[i]=key;
        return true;
    }
    internal static string Name(int key){
        if(key>=48 && key<=57 || key>=65 && key<=90)return ((char)key).ToString();
        if(key>=96 && key<=105)return "Num "+(key-96);
        switch(key){
            case 0:return "—";
            case 1:return "LMB";case 2:return "RMB";case 4:return "MMB";
            case 5:return "Mouse 4";case 6:return "Mouse 5";
            case 8:return "Backspace";case 16:return "Shift";case 17:return "Ctrl";
            case 20:return "Caps Lock";case 33:return "Page Up";case 34:return "Page Down";
            case 37:return "←";case 38:return "↑";case 39:return "→";case 40:return "↓";
            case 106:return "Num *";case 107:return "Num +";case 108:return "Num ,";
            case 109:return "Num -";case 110:return "Num .";case 111:return "Num /";
            case 186:return ";";case 187:return "=";case 188:return ",";case 189:return "-";
            case 190:return ".";case 191:return "/";case 192:return "`";
            case 219:return "[";case 220:return "\\";case 221:return "]";case 222:return "'";case 226:return "OEM 102";
            case WheelUp:return "Wheel up";case WheelDown:return "Wheel down";
            default:return ((Keys)key).ToString();
        }
    }
}
}

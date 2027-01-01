using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Globalization;

namespace EvilDead {
// Mirrors the keys and supported values read by src/debug_menu.cpp.
// Keep full precision when leaving a setting alone, including the 8-bit master gain.
internal sealed class Setting {
    public readonly string Key,Label,Hint;
    public readonly int Default,Min,Max;
    public readonly string[] Choices;
    readonly int[] values;
    public int Value;
    public bool Slider {get{return Choices==null;}}
    public bool Toggle {get{return Choices!=null && Choices.Length==2 && Choices[0]=="Off" && Choices[1]=="On";}}
    public bool Launcher {get{return Key.StartsWith("Launcher",StringComparison.Ordinal);}}
    public Setting(string key,string label,string hint,int defaultValue,string[] choices=null,int[] choicesValues=null,
                   int min=0,int max=1){
        Key=key;Label=label;Hint=hint;Default=Value=defaultValue;
        Choices=choices;values=choicesValues;
        Min=min;Max=choices==null?max:choices.Length-1;
    }
    public int Index {get{return values==null?Value:Array.IndexOf(values,Value);}}
    public bool Accepts(int value){return values==null ? value>=Min && value<=Max : Array.IndexOf(values,value)>=0;}
    public void Load(int value){
        if(values==null)Value=value<Min||value>Max?Default:value;
        else {
            Value=Default;
            if(Key=="FrameRate" && value>=30 && value<=240){
                Value=values[0];
                foreach(int v in values)if(Math.Abs(value-v)<Math.Abs(value-Value))Value=v;
            }else if(Key=="SubtitleScale" && value>=75 && value<=200)Value=(value+12)/25*25;
            else if(Array.IndexOf(values,value)>=0)Value=value;
        }
    }
    public void Step(int delta){
        if(Slider){
            int step=Key=="MasterLevel"||Key=="MouseSensitivity"?5:Key=="LauncherVolume"?2:1;
            Value=Math.Min(Max,Math.Max(Min,Value+delta*step));
        }else{
            int next=(Index+delta+Choices.Length)%Choices.Length;
            Value=values==null?next:values[next];
        }
    }
    public string Text{
        get {
            if(Choices!=null)return Choices[Index];
            if(Key=="MouseSensitivity")return Value+"%";
            if(Key=="FovOffset")return Value==0?"Original":Value.ToString("+0;-0")+"°";
            return ((Value*100+Max/2)/Max).ToString()+"%";
        }
    }
}
internal sealed class Settings {
    internal const string DefaultMap="0123456789ABCDEF";
    internal const int Audio=2, Controls=3;
    internal static readonly string[] Categories={"Display","Graphics","Audio","Controls","Interface"};
    static readonly string[] OnOff={"Off","On"};
    static readonly string[] Tracks={"After Midnight","Dearborn","Museum"};
    public readonly Setting[][] Pages;
    public readonly Setting Music,Volume,Track;
    public readonly Setting UpdateNotices=new Setting("LauncherUpdateNotices","Update notifications",
        "Check GitHub for new releases when the launcher opens. You choose when to install.",1,OnOff);
    public readonly Setting Prompts=new Setting("ButtonPrompts","Button prompts",
        "Auto follows the active controller. Choose a style if your input software hides the controller type.",
        0,new[]{"Auto","Xbox","PlayStation"});
    public string Map;
    string initialMap;
    internal readonly DesktopBindings Desktop=new DesktopBindings();
    string initialDesktop;
    readonly List<string> ids=new List<string>{""};
    // WinMM reports the same endpoint identifiers the game saves through WASAPI.
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    struct Caps {
        public ushort manufacturer,product;
        public uint version;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string name;
        public uint formats;
        public ushort channels,reserved;
        public uint support;
    }
    [DllImport("winmm.dll")]static extern uint waveOutGetNumDevs();
    [DllImport("winmm.dll",CharSet=CharSet.Unicode)]static extern uint waveOutGetDevCaps(UIntPtr device,out Caps caps,int size);
    [DllImport("winmm.dll",EntryPoint="waveOutMessage")]static extern uint Message(IntPtr device,uint msg,out uint bytes,UIntPtr unused);
    [DllImport("winmm.dll",EntryPoint="waveOutMessage",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint Endpoint(IntPtr device,uint msg,StringBuilder name,UIntPtr bytes);
    Setting Output(){
        var names=new List<string>{"System default"};
        uint count=waveOutGetNumDevs();
        for(uint i=0;i<count;i++){
            IntPtr dev=new IntPtr(i);
            uint bytes;Caps caps;
            if(waveOutGetDevCaps((UIntPtr)i,out caps,Marshal.SizeOf(typeof(Caps)))!=0 ||
               Message(dev,0x812,out bytes,UIntPtr.Zero)!=0 || bytes<4 || bytes>1024)continue;
            var id=new StringBuilder((int)bytes/2);
            if(Endpoint(dev,0x811,id,(UIntPtr)bytes)!=0 || id.Length==0 || ids.Contains(id.ToString()))continue;
            ids.Add(id.ToString());names.Add(caps.name);
        }
        string current=Read("OutputDevice");
        if(!ids.Contains(current)){ids.Add(current);names.Add("Saved device (offline)");}
        return new Setting("OutputDevice","Game output","Select the output for Boomstick. Launcher music uses the Windows default device.",0,names.ToArray());
    }
    readonly Dictionary<Setting,int> initial=new Dictionary<Setting,int>();
    readonly string path;
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]
    static extern uint GetPrivateProfileString(string section,string key,string fallback,StringBuilder result,int size,string file);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool WritePrivateProfileString(string section,string key,string value,string file);
    string Read(string key,string section="Groovy"){
        var result=new StringBuilder(256);
        GetPrivateProfileString(section,key,"",result,result.Capacity,path);
        return result.ToString();
    }
    int ReadNumber(string key,int fallback,string section="Groovy"){
        int n;
        return int.TryParse(Read(key,section),NumberStyles.Integer,CultureInfo.InvariantCulture,out n)?n:fallback;
    }
    static void Write(string file,string key,string value,string section="Groovy"){
        if(!WritePrivateProfileString(section,key,value,file))throw new IOException("Cannot write settings.");
    }
    // Same order and profile keys as the in-game Display menu.
    const int Custom=4;
    readonly int[][] profiles={
        new[]{ 480,0,0, 1,0,0}, // Original
        new[]{ 720,0,0, 2,0,0}, // Low
        new[]{1080,1,1, 8,1,1}, // Balanced
        new[]{2160,1,1,16,1,1}  // Ultra
    };
    readonly Setting preset=new Setting("GraphicsPreset","Graphics preset",
        "Changes resolution and graphics quality. Custom recalls your last manual settings.",2,
        new[]{"Original","Low","Balanced","Ultra","Custom"});
    readonly Setting[] quality;
    int[] custom,initialCustom;
    int[] CaptureQuality(){return Array.ConvertAll(quality,s=>s.Value);}
    int MatchPreset(){
        for(int n=0;n<profiles.Length;n++)
            if(quality.Select(s=>s.Value).SequenceEqual(profiles[n]))return n;
        return Custom;
    }
    void LoadPreset(){
        int saved=ReadNumber(preset.Key,-1), match=MatchPreset();
        preset.Value=saved<0 || saved>Custom ? match : saved==match ? saved : Custom;
        initial[preset]=preset.Value;
        custom=CaptureQuality();
        if(preset.Value!=Custom){
            var values=Array.ConvertAll(quality,s=>ReadNumber("Custom"+s.Key,-1));
            if(quality.Select((s,i)=>s.Accepts(values[i])).All(valid=>valid))custom=values;
        }
        initialCustom=(int[])custom.Clone();
    }
    public void Step(Setting row,int delta){
        row.Step(delta);
        if(row==preset){
            int[] values=preset.Value==Custom ? custom : profiles[preset.Value];
            for(int i=0;i<quality.Length;i++)quality[i].Value=values[i];
        }else if(Array.IndexOf(quality,row)>=0){
            preset.Value=Custom;
            custom=CaptureQuality();
        }
    }
    // Until the player changes this setting, use the game's saved preference.
    static int OriginalVibration(string folder){
        try{
            string file=Path.Combine(folder,"UDATA","5451000b","1A3F1B2E4ADD","OPTIONS.DAT");
            if(File.Exists(file))using(var data=new BinaryReader(File.OpenRead(file))){
                if(data.BaseStream.Length==52){
                    data.BaseStream.Position=0x10;
                    return data.ReadUInt32()==0?0:1;
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return 1;
    }
    public Settings(bool installed){
        string folder=Environment.GetEnvironmentVariable("RECOMP_SAVE_DIR");
        if(string.IsNullOrEmpty(folder))folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"xboxrecomp");
        path=Path.GetFullPath(Path.Combine(folder,"EvilDead-Groovy.ini"));
        Music=new Setting("LauncherMusic","Launcher music","Use M on either game tab to mute or resume the launcher soundtrack.",1,OnOff);
        Track=new Setting("LauncherTrack","Soundtrack",installed?"After Midnight is the launcher theme. The other tracks play from your Xbox files.":"Install Boomstick to add the Dearborn and Museum tracks.",0,installed?Tracks:new[]{Tracks[0]});
        Volume=new Setting("LauncherVolume","Launcher volume","Preview the music level here. It stops when you play or minimize the launcher.",44,null,null,0,100);
        Pages=new[]{
            new[]{
                preset,
                new Setting("WindowMode","Window mode","Borderless fills your display without taking exclusive control.",1,new[]{"Windowed","Borderless","Fullscreen"}),
                new Setting("RenderHeight","Resolution","Sets the game’s rendering resolution. Original uses the 4:3 Xbox frame.",1080,
                    new[]{"Original (4:3)","720p","1080p","1440p","4K"},new[]{480,720,1080,1440,2160}),
                new Setting("FrameRate","Frame rate","Higher limits need more processing power. Start with 60 fps.",60,
                    new[]{"30 fps","60 fps","90 fps","120 fps","240 fps"},new[]{30,60,90,120,240}),
                new Setting("VSync","Vertical sync","Match the display refresh cycle to reduce screen tearing.",0,OnOff),
                new Setting("FovOffset","Field of view","Adjust the original camera angle from −10° to +6°.",0,null,null,-10,6),
                new Setting("FillMovies","Movie framing","Fit keeps the whole picture. Fill crops the edges to fit the screen.",0,new[]{"Fit","Fill"}),
                new Setting("BackgroundGameplay","When unfocused","Choose what happens when you switch away from the game.",1,new[]{"Pause","Keep running"})
            },
            new[]{
                new Setting("EnhancedWorldLighting","Lighting","Use original or enhanced lighting across all chapters and the museum.",1,new[]{"Original","Enhanced"}),
                new Setting("AntiAliasing","Anti-aliasing","FXAA softens stair-stepped edges on characters and scenery.",1,new[]{"Off","FXAA"}),
                new Setting("TextureFiltering","Texture filtering","Higher filtering keeps angled surfaces clear in the distance.",8,
                    new[]{"Original","2×","4×","8×","16×"},new[]{1,2,4,8,16}),
                new Setting("Reflections","Reflections","Show reflections on supported surfaces and weapons.",1,OnOff),
                new Setting("EnhancedArt","Enhanced artwork","Use the higher-resolution artwork where available.",1,OnOff)
            },
            new[]{
                Music,Track,Volume,
                new Setting("MasterLevel","Game volume","Adjust the game’s master volume. Music and effects can be mixed in the game.",255,null,null,0,255),
                new Setting("Mute","Mute game","Silence all in-game sounds without changing the saved volume.",0,OnOff),
                new Setting("BackgroundAudio","Background audio","Choose whether the game stays audible when you switch windows.",1,new[]{"Mute when away","Keep playing"}),
                Output(),
                new Setting("AshleyVoice","Ashley voice","Choose who speaks while wearing the Ashley K. Williams outfit.",1,new[]{"Ash","Ashley"})
            },
            new[]{
                new Setting("SwapSticks","Movement stick","The other stick controls the camera.",0,new[]{"Left","Right"}),
                new Setting("InvertCameraX","Invert stick X","Reverse horizontal camera movement on the controller.",1,OnOff),
                new Setting("InvertCameraY","Invert stick Y","Reverse vertical camera movement on the controller.",1,OnOff),
                Prompts,
                new Setting("Vibration","Vibration","Feel impacts on the active Xbox or PlayStation controller.",1,OnOff),
                new Setting("MouseSensitivity","Mouse sensitivity","Adjust how far the camera turns. Press F2 in game to see the controls.",100,min:10,max:250),
                new Setting("MouseInvertY","Invert mouse Y","Move the mouse forward to look down.",0,OnOff),
                new Setting("MouseTargetFlick","Switch target","While locked on, switch targets with a sideways mouse flick or with the wheel.",1,new[]{"Mouse wheel","Mouse flick"})
            },
            new[]{
                new Setting("SubtitleScale","Subtitle size","Scale in-game subtitles independently of the display resolution.",100,
                    new[]{"75%","100%","125%","150%","175%","200%"},new[]{75,100,125,150,175,200}),
                new Setting("MiniMap","Mini map","Show a small map during gameplay.",0,OnOff),
                new Setting("ShowCostumes","Show costumes","Use your selected costume where supported. Unlock progress is unchanged.",1,OnOff),
                UpdateNotices
            }
        };
        int width=ReadNumber("RenderWidth",1920);
        if(width<960||width>3840)width=1920;
        int legacy=ReadNumber("MasterVolume",100);
        if(legacy<0 || legacy>100)legacy=100;
        foreach(var page in Pages)foreach(var s in page){
            int value=ReadNumber(s.Key,s.Default,s.Launcher?"Launcher":"Groovy");
            if(s.Key=="RenderHeight"){
                value=ReadNumber(s.Key,0);
                if(value<480 || value>2160)value=width<=1280?720:width<=1920?1080:width<=2560?1440:2160;
            }
            if(s.Key=="MasterLevel" && (ReadNumber(s.Key,-1)<0||value>255))value=(legacy*255+50)/100;
            if(s.Key=="Vibration" && ReadNumber(s.Key,-1)<0)value=OriginalVibration(folder);
            if(s.Key=="OutputDevice")value=ids.IndexOf(Read(s.Key));
            s.Load(value);
            initial[s]=s.Value;
        }
        quality=new[]{"RenderHeight","EnhancedWorldLighting","AntiAliasing","TextureFiltering","Reflections","EnhancedArt"}
            .Select(key=>Pages.SelectMany(page=>page).Single(s=>s.Key==key)).ToArray();
        LoadPreset();
        Map=Read("ButtonMap");
        char[] sorted=Map.ToCharArray();Array.Sort(sorted);
        if(new string(sorted)!=DefaultMap)Map=DefaultMap;
        initialMap=Map;
        Desktop.Load(Read("KeyboardMouseMap"));
        initialDesktop=Desktop.Encode();
    }
    public void Remap(int logical,int step){
        char[] next=Map.ToCharArray();
        char desired=DefaultMap[(DefaultMap.IndexOf(Map[logical])+step+16)%16];
        next[Map.IndexOf(desired)]=Map[logical];
        next[logical]=desired;
        Map=new string(next);
    }
    public void Defaults(int page){
        foreach(Setting s in Pages[page])s.Value=s.Default;
        if(page==0 || page==1){
            preset.Value=MatchPreset();
            if(preset.Value==Custom)custom=CaptureQuality();
        }
        if(page==Controls){Map=DefaultMap;Desktop.Reset();}
    }
    public bool Changed{
        get{
            foreach(var pair in initial)if(pair.Key.Value!=pair.Value)return true;
            return Map!=initialMap || Desktop.Encode()!=initialDesktop || !custom.SequenceEqual(initialCustom);
        }
    }
    public bool Commit(){
        if(!Changed)return true;
        string temp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{
            // Patch a fresh copy so unrelated keys, other profile sections
            // and settings changed in-game are never replaced by our defaults.
            Directory.CreateDirectory(Path.GetDirectoryName(path));
            bool existing=File.Exists(path);
            if(existing)File.Copy(path,temp);
            foreach(var pair in initial){
                Setting s=pair.Key;
                if(s.Value==pair.Value)continue;
                Write(temp,s.Key,s.Key=="OutputDevice"?ids[s.Value]:s.Value.ToString(CultureInfo.InvariantCulture),s.Launcher?"Launcher":"Groovy");
                if(s.Key=="MasterLevel")Write(temp,"MasterVolume",((s.Value*100+127)/255).ToString());
            }
            if(!custom.SequenceEqual(initialCustom) || (initial[preset]==Custom && preset.Value!=Custom)){
                for(int i=0;i<quality.Length;i++)
                    Write(temp,"Custom"+quality[i].Key,custom[i].ToString(CultureInfo.InvariantCulture));
            }
            if(Map!=initialMap)Write(temp,"ButtonMap",Map);
            if(Desktop.Encode()!=initialDesktop)Write(temp,"KeyboardMouseMap",Desktop.Encode());
            if(existing)File.Replace(temp,path,null);
            else File.Move(temp,path);
            foreach(var page in Pages)foreach(var s in page)initial[s]=s.Value;
            initialCustom=(int[])custom.Clone();
            initialMap=Map;
            initialDesktop=Desktop.Encode();
            return true;
        }catch(IOException){return false;}
        catch(UnauthorizedAccessException){return false;}
        finally{
            try{if(File.Exists(temp))File.Delete(temp);}
            catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
}
}

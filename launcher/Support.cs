using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace EvilDead {
internal static class Support {
    const string Issues="https://github.com/AceOveKings/Evil-Dead-A-Fistful-of-Boomstick-Groovy-Edition/issues/new";
    const int MaxBytes=256*1024;
    internal static readonly string Version=BuildVersion(typeof(Launcher).Assembly.GetName().Version);
    static string BuildVersion(Version v){
        return "v"+v.ToString(3)+(v.Revision>0?"-rc"+v.Revision:"");
    }

    // Only the two known text logs. A path can include spaces, so redact the
    // rest of that line instead of trying to guess where a filename ends.
    static string ReadLog(string path){
        try{
            if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)return null;
            using(var file=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
                int size=(int)Math.Min(file.Length,MaxBytes);
                bool tail=file.Length>size;
                if(tail)file.Seek(-size,SeekOrigin.End);
                using(var reader=new BinaryReader(file)){
                    string text=Encoding.UTF8.GetString(reader.ReadBytes(size));
                    if(tail){
                        int nl=text.IndexOf('\n');
                        text="[Earlier entries omitted]\n"+(nl<0?"":text.Substring(nl+1));
                    }
                    text=Regex.Replace(text,@"(?im)^.*(?:authorization|password|passwd|token|secret|api[_-]?key|cookie|@|https?://).*$","[private entry removed]");
                    text=Regex.Replace(text,@"(?im)(?:[a-z]:[\\/]|\\\\|//|/(?:home|Users)/).*","[local path]");
                    foreach(string name in new[]{Environment.UserName,Environment.MachineName})
                        if(!String.IsNullOrEmpty(name))
                            text=Regex.Replace(text,@"(?i)(?<!\w)"+Regex.Escape(name)+@"(?!\w)","[private]");
                    return text;
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}
        return null;
    }
    static void Include(ZipArchive archive,string name,string data){
        using(var output=new StreamWriter(archive.CreateEntry(name).Open(),new UTF8Encoding(false)))
            output.Write(data);
    }
    static string Summary(string name,string text){
        if(text==null)return name+" unavailable";
        int errors=Regex.Matches(text,@"(?im)^.*\b(?:ERROR|FATAL|Traceback)\b").Count;
        int warnings=Regex.Matches(text,@"(?im)^.*\bWARN(?:ING)?\b").Count;
        return name+"   "+errors+(errors==1?" error, ":" errors, ")+warnings+(warnings==1?" warning":" warnings");
    }
    // Some support forms take just Report.txt. Keep the renderer and latest
    // gameplay sample there, without putting hardware names in the issue URL.
    static string GraphicsSummary(string game){
        if(game==null)return "";
        string result="";
        foreach(string pattern in new[]{
            @"(?m)\[GPU *\] (Renderer=(?:software|D3D11(?: vendor=[0-9A-F]{4,8} device=[0-9A-F]{4,8} name=[\w .()+\-®™]{1,128})?))\r?$",
            @"(?m)\[PERF *\] (PLAY render=\d+x\d+ cap=\d+ vsync=-?\d+ lights=\d+ game_fps=\d+ present_fps=\d+ slow=\d+ max_ms=\d+ read_ms=\d+)\r?$"
        }){
            var matches=Regex.Matches(game,pattern);
            if(matches.Count!=0)result+="\n"+matches[matches.Count-1].Groups[1].Value;
        }
        return result;
    }
    internal static string CreateReport(string home,string data,string folder,bool managed,out string url){
        string game=ReadLog(Path.Combine(home,"xbox_kernel.log"));
        string setup=ReadLog(Path.Combine(data,"Setup.log"));
        string info="Groovy Edition "+Version+" / "+(managed?"RecompLauncher":"Standalone")+
                    "\nWindows "+Environment.OSVersion.Version+" / "+Environment.ProcessorCount+" logical processors"+
                    "\n"+Summary("xbox_kernel.log",game)+"\n"+Summary("Setup.log",setup);
        // Only structured numeric samples and counts can enter a browser URL.
        // Never include raw log messages or files in a web request.
        if(game!=null){
            var samples=Regex.Matches(game,@"\bSURV map=\d{1,3} wave=\d{1,7} sec=\d{1,7} fps=\d{1,4} slow=\d{1,6} audio_ms=\d{1,5} underruns=\d{1,9}\b");
            if(samples.Count!=0)info+="\n"+samples[samples.Count-1].Value;
            var audio=Regex.Matches(game,@"\b(?:F1|L3\+R3) audio_ms=\d{1,6} underruns=\d{1,10}\b");
            if(audio.Count!=0)info+="\n"+audio[audio.Count-1].Value;
        }
        string name="Boomstick-"+DateTime.Now.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N").Substring(0,6)+".zip";
        string body="## What happened?\n\n\n## How can we reproduce it?\n1. \n\n## What did you expect?\n\n\n"+
                    "## Game mode, level and controls\n\n\n## Diagnostics\n~~~\n"+info+"\n~~~\n\n"+
                    "<!-- Review "+name+" and drag it into this issue before submitting. Reports are public. -->";
        url=Issues+"?title="+Uri.EscapeDataString("[Bug] ")+"&body="+Uri.EscapeDataString(body);
        Directory.CreateDirectory(folder);
        string path=Path.Combine(folder,name);
        using(var file=File.Open(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
        using(var archive=new ZipArchive(file,ZipArchiveMode.Create)){
            Include(archive,"Report.txt",info+GraphicsSummary(game)+"\nLog excerpts include up to the last 256 KiB per file.\n");
            if(game!=null)Include(archive,"xbox_kernel.log",game);
            if(setup!=null)Include(archive,"Setup.log",setup);
        }
        return path;
    }
}

internal sealed partial class Launcher {
    // The notice may arrive while Help is already open. Only arm the install
    // button when the player opens the notice or explicitly checks for updates.
    string availableTag="", updateTag="", supportStatus="";
    bool updating, requestedCheck;
    Task<string> releaseCheck;
    DateTime nextCheck=DateTime.MinValue;
    bool CanReview {get{return availableTag!="" && settings.UpdateNotices.Value!=0 && releaseCheck==null;}}
    bool ShowNotice {get{return availableTag!="" && settings.UpdateNotices.Value!=0 &&
        game==null && !busy && !playOnly && options==null && browser==null && !help && !drag;}}

    static string LookupRelease(){
        try{
            // --check only reads release metadata and prints a single result.
            var info=RecompLauncher.Worker("--check "+Support.Version,"updates.py");
            using(var p=Process.Start(info)){
                if(!p.WaitForExit(25000)){p.Kill();return "";}
                string line=p.StandardOutput.ReadToEnd().Trim();
                if(p.ExitCode==0 || line.StartsWith("ERROR|"))return line;
            }
        }catch(Exception){}
        return "";
    }
    void InspectUpdate(){
        if(availableTag=="")return;
        if(RecompLauncher.Storage==null){
            updateTag=availableTag;
            supportStatus="Choose Back to keep playing this version.";
        }else supportStatus=availableTag+" is available. Update it from your RecompLauncher library.";
    }
    void FinishLookup(string result){
        bool manual=requestedCheck && help && game==null;
        requestedCheck=false;
        bool current=result=="CURRENT|"+Support.Version;
        bool found=Regex.IsMatch(result,@"^NEW\|v[0-9]{1,5}\.[0-9]{1,5}\.[0-9]{1,5}(-rc[1-9][0-9]{0,4})?\z");
        nextCheck=DateTime.UtcNow.AddMinutes(found||current?240:15);
        if(current)availableTag="";
        if(found && (manual || settings.UpdateNotices.Value!=0))availableTag=result.Substring(4);
        if(updateTag!=availableTag)updateTag="";
        if(manual){
            if(found)InspectUpdate();
            else if(current)supportStatus="You’re up to date.";
            else supportStatus=result.StartsWith("ERROR|")?result.Substring(6):
                "Couldn’t check for updates. Check your connection and try again.";
            // A held confirm or a click already in progress must not install.
            ClearFocus();
            if(padActive)FocusPad();
        }
        if(manual || found || current)Invalidate();
    }
    void PollUpdates(){
        if(releaseCheck!=null && releaseCheck.IsCompleted){
            FinishLookup(releaseCheck.Result);
            releaseCheck=null;
        }
        if(releaseCheck==null && started && !playOnly && game==null && Visible &&
           WindowState!=FormWindowState.Minimized && !busy && !help && !drag &&
           options==null && browser==null && settings.UpdateNotices.Value!=0 && DateTime.UtcNow>=nextCheck)
            releaseCheck=Task.Run(()=>LookupRelease());
    }
    static bool OpenShell(string path,string args){
        try{
            Process.Start(new ProcessStartInfo(path,args){UseShellExecute=true});
            return true;
        }catch(Exception){return false;}
    }
    void ReportBug(){
        string url,zip;
        try{
            string folder=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                       "Evil Dead Launcher","Reports");
            // A live game always reports its own logs. Only fall back to the
            // latest library session when opening the launcher after a run.
            string library=RecompLauncher.Storage??Path.Combine(root,"recompdata");
            string managedHome=Path.Combine(library,"Boomstick");
            bool managed=RecompLauncher.Storage!=null;
            if(!managed && game==null){
                string localLog=Path.Combine(home,"xbox_kernel.log");
                managed=File.GetLastWriteTimeUtc(Path.Combine(managedHome,"xbox_kernel.log"))>File.GetLastWriteTimeUtc(localLog) ||
                    (!File.Exists(localLog) && File.GetLastWriteTimeUtc(Path.Combine(library,"Setup.log"))>
                                               File.GetLastWriteTimeUtc(Path.Combine(data,"Setup.log")));
            }
            zip=Support.CreateReport(managed?managedHome:home,managed?library:data,folder,managed,out url);
        }catch(Exception){
            supportStatus="Couldn’t save logs. Check free space and write access in Local AppData, then try again.";
            return;
        }
        bool selected=OpenShell(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"explorer.exe"),
                                "/select,"+Quote(zip));
        bool opened=OpenShell(url,"");
        supportStatus=!opened?"Couldn’t open the browser. Use Issues on the project’s GitHub page. The report is in Local AppData under Evil Dead Launcher\\Reports.":
            !selected?"Find the ZIP in %LOCALAPPDATA%\\Evil Dead Launcher\\Reports and drag it onto the issue.":
            "Review the selected ZIP, drag it into the issue and submit on GitHub. Nothing was posted automatically.";
    }

    void CheckUpdate(){
        if(game!=null)return;
        if(updateTag==""){
            if(CanReview && RecompLauncher.Storage==null){
                InspectUpdate();return;
            }
            requestedCheck=true;
            supportStatus="Checking GitHub for updates…";
            if(releaseCheck==null)releaseCheck=Task.Run(()=>LookupRelease());
            return;
        }
        if(RecompLauncher.Storage!=null || updateTag!=availableTag || releaseCheck!=null)return;
        string install=updateTag;
        bool previousTab=regen;
        updating=busy=true;cancel=help=regen=false;updateTag=supportStatus="";
        percent=0;stage="Checking GitHub for updates";
        ThreadPool.QueueUserWorkItem(delegate {
            string outcome="",flag="";
            try{
                string args="--stage "+Support.Version+" "+install;
                using(var p=Process.Start(RecompLauncher.Worker(args,"updates.py"))){
                    flag=Path.Combine(data,"cancel-"+p.Id);
                    Later(delegate{signal=flag;if(cancel)Stop();});
                    string line;
                    while((line=p.StandardOutput.ReadLine())!=null){
                        string[] parts=line.Split(new[]{'|'},3);
                        int progress;
                        if(parts.Length==3 && parts[0]=="STEP" && int.TryParse(parts[1],out progress)){
                            int value=progress;
                            Later(delegate{percent=Math.Max(0,Math.Min(100,value));stage=parts[2];Invalidate();});
                        }else if(parts.Length==2)outcome=line;
                    }
                    p.WaitForExit();
                    if(p.ExitCode!=0 && !outcome.StartsWith("ERROR|"))outcome="";
                }
            }catch(Exception){outcome="";}
            Later(delegate{
                signal="";updating=busy=false;ClearFocus();
                if(flag!="")try{File.Delete(flag);}catch(Exception){}
                if(quitting){Close();return;}
                regen=previousTab;help=true;
                if(cancel)supportStatus="Update cancelled. No installed files changed.";
                else if(outcome.StartsWith("ERROR|")){
                    availableTag="";
                    supportStatus=outcome.Substring(6);
                }else if(Regex.IsMatch(outcome,@"^READY\|\.update-[a-z0-9_]{8,32}$")){
                    string runner=Path.Combine(root,outcome.Substring(6),"runner");
                    try{
                        var info=new ProcessStartInfo(Path.Combine(runner,"python.exe")){
                            Arguments="-I -B -X utf8 "+Quote(Path.Combine(runner,"updates.py"))+" --apply "+Process.GetCurrentProcess().Id,
                            WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true
                        };
                        using(Process child=Process.Start(info)){
                            if(child!=null){Close();return;}
                        }
                    }catch(Exception){}
                    supportStatus="Couldn’t start the installer. Your current installation is unchanged.";
                }else supportStatus="Couldn’t run the updater. Check that Data is intact and try again.";
                cancel=false;Invalidate();
            });
        });
    }
}
}

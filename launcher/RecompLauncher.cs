using System;
using System.Diagnostics;
using System.IO;
using System.Text;

namespace EvilDead {
// Both Easy Setup and Play use the same shipped executable. With no flags
// the regular launcher remains available, including Skip Easy Setup.
internal static class RecompLauncher {
    static readonly string Root=AppDomain.CurrentDomain.BaseDirectory;
    internal static string Storage {get; private set;}
    internal static string Home {get{return Path.Combine(Storage??Root,"Boomstick");}}
    internal static string GameExe {get{return Path.Combine(
        Storage==null?Home:Path.Combine(Root,@"Data\bin"),"evil_dead_recomp.exe");}}

    internal static void Configure(bool command){
        string path=Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA");
        if(String.IsNullOrEmpty(path)){
            if(!command)return;
            path=Path.Combine(Root,"recompdata");
        }
        Storage=Path.GetFullPath(path);
        if(Storage.Length>135)throw new IOException("Choose a shorter RecompLauncher library path.");
        string profile=Path.Combine(Storage,"profile");
        Directory.CreateDirectory(profile);
        Environment.SetEnvironmentVariable("RECOMPLAUNCHER_DATA",Storage);
        Environment.SetEnvironmentVariable("RECOMP_SAVE_DIR",profile);
    }

    internal static ProcessStartInfo Worker(string args,string script="offline.py"){
        string bin=Path.Combine(Root,@"Data\Runtime");
        var info=new ProcessStartInfo(Path.Combine(bin,"python.exe")){
            Arguments="-I -B -u -X utf8 "+Launcher.Quote(Path.Combine(bin,script))+" "+args,
            WorkingDirectory=Root,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,StandardOutputEncoding=Encoding.UTF8
        };
        info.EnvironmentVariables.Remove("PYTHONHOME");
        info.EnvironmentVariables.Remove("PYTHONPATH");
        return info;
    }

    // WinExe has no console window. Write directly to the inherited pipe
    // so progress reaches the setup screen immediately, in UTF-8 without BOM.
    static StreamWriter output;
    internal static void Report(string line){
        if(output==null)output=new StreamWriter(Console.OpenStandardOutput(),new UTF8Encoding(false)){AutoFlush=true};
        output.WriteLine(line);
    }
    internal static int Run(string[] args){
        try {
            if(args[0]=="--prepare"){
                string command="--prepare";
                if(args.Length==2 && args[1].StartsWith("--game=",StringComparison.Ordinal)
                   && args[1].Length>7 && args[1].IndexOf('"')<0)
                    command+=" "+Launcher.Quote(Path.GetFullPath(args[1].Substring(7)));
                else if(args.Length!=1){
                    Report("wrong-input game Choose an Xbox ISO, XISO or extracted game folder.");
                    return 20;
                }
                using(var worker=Process.Start(Worker(command))){
                    string line;
                    while((line=worker.StandardOutput.ReadLine())!=null)Report(line);
                    worker.WaitForExit();
                    return worker.ExitCode;
                }
            }
            if(!File.Exists(GameExe) || !File.Exists(Path.Combine(Home,"installation.tsv")) ||
               !File.Exists(Path.Combine(Home,@"game\Default.xbe")) ||
               !File.Exists(Path.Combine(Home,"prepared.json"))){
                Report("Run Easy Setup to prepare the game first.");
                return 20;
            }
            var start=new ProcessStartInfo(GameExe){WorkingDirectory=Home,UseShellExecute=false};
            using(var game=Process.Start(start)){
                game.WaitForExit();
                return game.ExitCode;
            }
        }catch(Exception e){
            Report("Could not start the game or setup. "+e.Message);
            return 21;
        }
    }
}
}

// Compile with the launcher's PNG resources and /main:LauncherTests. No game files needed.
using System;
using System.IO;
using System.IO.Compression;
using System.Drawing;
using System.Windows.Forms;
using EvilDead;

// Exercise the live session without starting a game or opening a browser.
namespace EvilDead {
internal sealed partial class Launcher {
    internal void TestUpdateNotices(){
        // Complete the same background task as the real launcher, offline.
        const string newer="NEW|v1.1.0-rc12";
        ready=true;
        status="All files verified";
        FinishLookup("ERROR|Offline");
        FinishLookup("CURRENT|"+Support.Version);
        FinishLookup("NEW|v1.0.0-rc7 --apply");
        if(ShowNotice || busy || help || error!="" || supportStatus!="" || status!="All files verified")
            throw new Exception("silent update check");
        PadInput(0);
        releaseCheck=System.Threading.Tasks.Task.FromResult(newer);
        PollUpdates();
        var box=Box(Hit.Notice);
        if(!ShowNotice || updateTag!="" || selection!=Hit.Primary || busy || help ||
            At(new Point(box.Left+5,box.Top+5))!=Hit.Notice || box.Top<=Box(Hit.Primary).Bottom || box.Bottom>=630)
            throw new Exception("update notice layout or focus");
        PadInput(2);PadInput(0);PadInput(2);PadInput(0);
        if(selection!=Hit.Notice)throw new Exception("controller notice navigation");
        PadInput(0x1000);PadInput(0);
        if(!help || busy || ShowNotice || updateTag!="v1.1.0-rc12" || selection==Hit.Update)
            throw new Exception("notice must open Help without installing");
        Back();
        if(!ShowNotice || busy || help)throw new Exception("defer update");

        // A result arriving with Help open must never change the user's
        // pending click from a check to an installation.
        availableTag="";
        ActivateHit(Hit.Help);
        FinishLookup(newer);
        if(updateTag!="")throw new Exception("armed an automatic installation");
        ActivateHit(Hit.Update);
        if(!help || busy || updateTag!="v1.1.0-rc12")throw new Exception("review update");
        Back();
        settings.UpdateNotices.Value=0;
        if(ShowNotice)throw new Exception("update notice opt out");
        ActivateHit(Hit.Help);
        releaseCheck=System.Threading.Tasks.Task.FromResult(newer);
        ActivateHit(Hit.Update);
        PollUpdates();
        if(!help || busy || updateTag!="v1.1.0-rc12")throw new Exception("manual update check");
    }
    internal void TestSessionMenu(){
        using(var session=System.Diagnostics.Process.GetCurrentProcess())
        using(var child=new Form()){
            game=session;
            try {
                FinishLookup("NEW|v1.1.0");
                if(ShowNotice || help || busy)throw new Exception("interrupted live game");
                if(IsGameWindow(IntPtr.Zero) || !IsGameWindow(child.Handle))
                    throw new Exception("game window ownership");
                ActivateHit(Hit.Options);
                if(options==null)throw new Exception("options during play");
                for(int i=0;i<Settings.Controls;i++)options.Key(Keys.Tab);
                for(int i=0;i<9;i++)options.Key(Keys.Down);
                options.Key(Keys.Enter);
                options.Key(Keys.Enter);
                var msg=new Message();
                var music=settings.Music.Value;
                if(!ProcessCmdKey(ref msg,Keys.M) || settings.Desktop[0]!='M' || settings.Music.Value!=music)
                    throw new Exception("bind M without muting music");
                options.Key(Keys.Enter);
                OnMouseDown(new MouseEventArgs(MouseButtons.XButton2,1,0,0,0));
                if(settings.Desktop[0]!=6 || options.Listening)throw new Exception("thumb button capture");
                options.Key(Keys.Tab);
                options.Key(Keys.Enter);
                OnMouseWheel(new MouseEventArgs(MouseButtons.None,0,0,0,-120));
                if(settings.Desktop[39]!=251 || options.Listening)throw new Exception("scroll capture");
                options.Key(Keys.Enter);
                OnDeactivate(EventArgs.Empty);
                if(options.Listening)throw new Exception("cancel capture on focus loss");
                options.Key(Keys.Escape);
                options.Key(Keys.Escape);
                if(options!=null)throw new Exception("return from options");
                if(!new Settings(true).Desktop.Original)throw new Exception("cancel PC changes");
                prev=-1;
                PadInput(0xc0); // Both clicks still held as focus arrives.
                if(help || options!=null)throw new Exception("held launcher shortcut");
                PadInput(0);
                PadInput(0x8000); // Y / Triangle
                if(!keys || selection!=Hit.Report)throw new Exception("report shortcut");
                PadInput(0);
                var actions=new System.Collections.Generic.List<Hit>(Actions());
                if(!help || !actions.Contains(Hit.Report) || !actions.Contains(Hit.Dismiss) ||
                   actions.Contains(Hit.Reimport) || actions.Contains(Hit.Update) ||
                   Box(Hit.Report).IntersectsWith(Box(Hit.Dismiss)))
                    throw new Exception("live report actions");
                ActivateHit(Hit.Reimport);
                ActivateHit(Hit.Update);
                if(!help || busy)throw new Exception("install during play");
                PadInput(0x2000); // B / Circle
                PadInput(0);
                if(help || !IsGameWindow(child.Handle))throw new Exception("return from game help");
            } finally { game=null; }
        }
    }
}
}

class LauncherTests {
    const int A=0x1000,B=0x2000,X=0x4000,Y=0x8000,Start=16,LB=256,RB=512,Right=8,Left=4,Down=2,Up=1;
    static void Check(bool value,string test){if(!value)throw new Exception(test);}
    static void Tap(Launcher app,params int[] buttons){
        foreach(int key in buttons){app.PadInput(key);app.PadInput(0);}
    }
    static void Click(Options view,int x,int y){
        var p=new Point(x,y);view.Down(p);view.Up(p);
    }
    static void DesktopControls(){
        var cfg=new Settings(true);
        var view=new Options(cfg,delegate{},delegate(bool ok){});
        var bindings=cfg.Desktop;
        var original=bindings.Encode();
        var pad=cfg.Map;
        Check(bindings.Original && cfg.Pages[Settings.Controls][7].Text=="Mouse flick","PC defaults");
        Check(cfg.Pages[Settings.Controls][7].Choices[0]=="Mouse wheel","wheel instead of flick");
        for(int i=0;i<Settings.Controls;i++)view.Key(Keys.Tab);
        Click(view,700,520);
        Click(view,700,224+5*26);
        Check(view.Listening,"arm fire");
        view.CaptureKey((int)Keys.F1);
        Check(view.Listening && bindings.Original,"launcher key reserved");
        view.CaptureKey(2);
        Check(!view.Listening && bindings[15]==2 && bindings[18]==1,"swap fire and aim");
        Click(view,700,224);
        view.CaptureKey(DesktopBindings.WheelUp);
        Check(view.Listening && bindings[0]=='W',"no wheel for held movement");
        view.CaptureKey((int)Keys.Escape);
        Check(!view.Listening,"cancel capture");
        Click(view,845,224+6*26);
        view.CaptureKey(5);
        Check(bindings[19]==5 && bindings[23]==0,"move spare mouse button");
        view.Key(Keys.Delete);
        Check(bindings[19]==0,"clear alternate");
        view.Key(Keys.Tab);
        view.Key(Keys.Enter);
        view.CaptureKey('G');
        Check(bindings[39]=='G',"weapons tab keyboard navigation");
        Click(view,700,224+4*26);
        view.CaptureKey(DesktopBindings.WheelDown);
        Check(bindings[51]==251 && bindings[54]==250,"swap scroll directions");
        var custom=bindings.Encode();
        var invalid=new DesktopBindings();
        invalid.Load(custom.Substring(0,9)+custom.Substring(3,2)+custom.Substring(11));
        Check(invalid.Original && original.Length==159,"reject duplicate controls");
        Click(view,905,640);
        Check(cfg.Changed && cfg.Commit(),"commit PC bindings");
        Check(new Settings(true).Desktop.Encode()==custom && new Settings(true).Map==pad,"reload PC bindings only");
        Click(view,700,520);
        Click(view,165,640);
        Check(bindings.Original && cfg.Map==pad && cfg.Commit(),"reset desktop only");
    }
    static void ControllerGlyphs(string dir){
        // All 16 binding rows must remain usable before the disc import.
        if(File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"Data\bin\boomstick_pad.dll"))){
            Check(Controller.Available,"native controller reader");
            using(var cross=Controller.Symbol(0))Check(cross!=null && cross.Width==128,"shared Cross icon");
        }
        PadArt.Load(dir);
        Check(Enum.GetValues(typeof(PadButton)).Length==Settings.DefaultMap.Length,"button count");
        using(var canvas=new Bitmap(160,50))
        using(var g=Graphics.FromImage(canvas)){
            Art.Quality(g);
            foreach(int kind in new[]{Controller.Xbox,Controller.DualShock,Controller.DualSense}){
            PadArt.Select(0,kind);
            foreach(PadButton key in Enum.GetValues(typeof(PadButton))){
                g.Clear(Color.Transparent);
                PadArt.Binding(g,key,80,25);
                using(var m=g.Transform)Check(m.IsIdentity,"transform after "+key);
                int ink=0;
                for(int y=0;y<canvas.Height;y++)for(int x=0;x<canvas.Width;x++){
                    if(canvas.GetPixel(x,y).A<40)continue;
                    Check(x>13 && x<147 && y>3 && y<47,"button bounds "+key);
                    ++ink;
                }
                Check(ink>160,"empty button "+key);
            }
            Check(PadArt.Label(PadButton.Back)==(kind==3?"Create":kind==2?"Share":"Back"),"controller back");
            }
            PadArt.Select(2,Controller.Xbox);
            Check(PadArt.Label(PadButton.LT)=="L2" && PadArt.Label(PadButton.RB)=="R1" &&
                  PadArt.Label(PadButton.Start)=="Options" && PadArt.Label(PadButton.LS)=="L3","PS override");
            PadArt.Select(1,Controller.DualSense);
            Check(PadArt.Label(PadButton.B)=="B" && PadArt.Label(PadButton.RT)=="RT","Xbox override");
            PadArt.Select(0,0);
        }
    }
    static void LauncherTitles(){
        // The new titles share space with the import prompt on one tab and
        // the Coming Soon stamp on the other. Check both drawing paths.
        foreach(float scale in new[]{.75f,1f,2.25f})
        using(var b=new Bitmap((int)(540*scale),(int)(450*scale)))
        using(var g=Graphics.FromImage(b)){
            Art.Quality(g);
            g.ScaleTransform(scale,scale);
            foreach(bool regen in new[]{false,true}){
                g.Clear(Color.Transparent);
                TitleArt.Header(g);
                TitleArt.Draw(g,regen);
                int header=0,main=0,subtitle=0,edition=0;
                for(int y=0;y<450;y+=2)for(int x=0;x<540;x+=2){
                    var c=b.GetPixel((int)(x*scale),(int)(y*scale));
                    if(c.A<80)continue;
                    if(y<82){
                        Check(x>=78 && x<207 && y>=8 && y<46,"launcher header clearance");
                        ++header;
                        continue;
                    }
                    Check(x>=46 && x<518 && y>=(regen?209:150) && y<411,"title clearance");
                    if(y<(regen?325:280) && c.R>140 && (regen?c.G>100:c.G<90))++main;
                    if(y>=(regen?340:288) && y<370 && c.R>160)++subtitle;
                    if(y>=382 && c.R>160)++edition;
                }
                Check(header>120 && main>1200 && subtitle>350,"missing title lettering");
                Check(regen?edition==0:edition>175,"Groovy Edition is only on Boomstick");
                if(!regen){
                    // The shadow just past the final D must stay neutral over the blue backdrop.
                    var shadow=b.GetPixel((int)(509*scale),(int)(212*scale));
                    Check(shadow.A>70 && shadow.R<12 && shadow.G<12 && shadow.B<12,"black title shadow");
                }
            }
        }
    }
    static void WindowControls(){
        using(var app=new Launcher())
        using(var canvas=new Bitmap(1,1))
        using(var g=Graphics.FromImage(canvas)){
            foreach(var size in new[]{new Size(1120,702),new Size(960,540),new Size(1024,768),
                                       new Size(1920,1032),new Size(3440,1440),new Size(3840,2160)}){
                var view=new Viewport(size);
                g.ResetTransform();
                view.Apply(g);
                using(var transform=g.Transform){
                    // Map two fixed content controls through the actual drawing transform.
                    var points=new[]{new PointF(161,517),new PointF(808,305)};
                    transform.TransformPoints(points);
                    Check(app.Box(Launcher.Hit.Primary).Contains(view.Local(Point.Round(points[0]))),"scaled play");
                    var slider=view.Local(Point.Round(points[1]));
                    Check(Math.Abs(slider.X-808)<=1 && Math.Abs(slider.Y-305)<=1,"scaled slider");
                }
            }
            app.ClientSize=new Size(1200,680);
            var frame=new Viewport(app.ClientSize).Frame;
            var min=app.Box(Launcher.Hit.Minimize);
            var max=app.Box(Launcher.Hit.Maximize);
            var close=app.Box(Launcher.Hit.Close);
            Check(frame.Contains(max) && min.Right<=max.Left && max.Right<=close.Left &&
                  close.Right==frame.Right-16 && max.Top==frame.Top+18,"window buttons");
            app.PadInput(0);
            Tap(app,Left,Left,A);
            Check(app.WindowState==FormWindowState.Maximized,"maximize via controller");
            Tap(app,A);
            Check(app.WindowState==FormWindowState.Normal,"restore without losing focus");
            Tap(app,Start);
            app.ActivateHit(Launcher.Hit.Maximize);
            Check(app.WindowState==FormWindowState.Maximized,"maximize in options");
            app.ActivateHit(Launcher.Hit.Maximize);
            Check(app.WindowState==FormWindowState.Normal,"restore in options");
        }
    }

    static void GraphicsPresets(string path){
        var cfg=new Settings(false);
        Setting preset=cfg.Pages[0][0];
        Check(preset.Text=="Balanced" && !cfg.Changed,"default preset");
        var view=new Options(cfg,delegate{},delegate{});
        Click(view,1038,197);
        Check(preset.Text=="Ultra" && cfg.Pages[0][2].Value==2160 && cfg.Pages[1][2].Value==16,"Ultra via pointer");
        cfg.Step(cfg.Pages[1][3],1);
        cfg.Step(cfg.Pages[0][2],-1);
        Check(preset.Text=="Custom" && cfg.Pages[0][2].Value==1440 && cfg.Pages[1][3].Value==0,"manual profile");
        cfg.Step(preset,1);
        Check(preset.Text=="Original" && cfg.Pages[0][2].Value==480 && cfg.Pages[1][0].Value==0 &&
              cfg.Pages[1][1].Value==0 && cfg.Pages[1][2].Value==1 && cfg.Pages[1][4].Value==0,"Original");
        cfg.Step(preset,1);
        Check(preset.Text=="Low" && cfg.Pages[0][2].Value==720 && cfg.Pages[1][2].Value==2,"Low");
        cfg.Step(preset,1);
        Check(preset.Text=="Balanced" && cfg.Pages[1][2].Value==8 && cfg.Pages[1][3].Value==1,"Balanced");
        Check(cfg.Commit() && !cfg.Changed,"preset save");
        cfg=new Settings(false);
        preset=cfg.Pages[0][0];
        cfg.Step(preset,1);cfg.Step(preset,1);
        Check(preset.Text=="Custom" && cfg.Pages[0][2].Value==1440 && cfg.Pages[1][3].Value==0 &&
              cfg.Pages[1][2].Value==16,"restore custom after restart");
        cfg.Step(cfg.Pages[0][3],1);
        cfg.Step(preset,-1);
        Check(preset.Text=="Ultra" && cfg.Pages[0][3].Value==90 && cfg.Commit(),"independent frame rate");
        Check(new Settings(true).Pages[0][0].Text=="Ultra","reload preset");
        File.Delete(path);
    }
    static void Reports(string dir){
        string home=Path.Combine(dir,"Boomstick"),reports=Path.Combine(dir,"Reports"),url;
        Directory.CreateDirectory(home);
        string log=Path.Combine(home,"xbox_kernel.log");
        File.WriteAllText(log,"WARN [PATH] private=Z:\\Profiles\\Test Owner\\UDATA\n"+
            "ERROR [FILE] asset unavailable\nAccount=user@example.org\nBearer token 123456\n"+
            "[12:00:00.000] INFO  [GPU   ] Renderer=D3D11 vendor=8086 device=1234 name=Intel(R) Example GPU\r\n"+
            "[PERF  ] PLAY render=3840x2160 cap=60 vsync=1 lights=1 game_fps=31 present_fps=31 slow=15 max_ms=79 read_ms=52\n"+
            "[PERF  ] PLAY render=1280x720 cap=60 vsync=0 lights=0 game_fps=60 present_fps=60 slow=0 max_ms=17 read_ms=2\r\n"+
            "[GPU   ] Renderer=D3D11 vendor=9999 device=1234 name=Fake private=foo\n"+
            "[PERF] SURV map=4 wave=10 sec=192 fps=59 slow=4 audio_ms=61 underruns=0\n"+
            "[AUDIO] F1 audio_ms=30 underruns=0\n[AUDIO] F1 audio_ms=46 underruns=2 private log text\n");
        File.WriteAllText(Path.Combine(dir,"Setup.log"),"Setup finished\nSource=\\\\server\\my folder\\disc.iso\n");
        File.WriteAllText(Path.Combine(home,"private.ini"),"private save");
        string zip;
        using(var live=File.Open(log,FileMode.Append,FileAccess.Write,FileShare.Read))
            zip=Support.CreateReport(home,dir,reports,true,out url);
        string body=Uri.UnescapeDataString(url);
        Check(body.StartsWith("https://github.com/AceOveKings/Evil-Dead-A-Fistful-of-Boomstick-Groovy-Edition/issues/new?") &&
              body.Contains(Support.Version) && body.Contains("RecompLauncher") && body.Contains("fps=59") &&
              body.Contains("F1 audio_ms=46 underruns=2") && !body.Contains("audio_ms=30") && !body.Contains("private log text") &&
              body.Contains("1 error, 1 warning") && !body.Contains("asset unavailable") && url.Length<1950,"issue template");
        using(var f=File.OpenRead(zip))
        using(var z=new ZipArchive(f,ZipArchiveMode.Read)){
            Check(z.Entries.Count==3 && z.GetEntry("Report.txt")!=null,"only expected logs");
            using(var r=new StreamReader(z.GetEntry("Report.txt").Open())){
                string s=r.ReadToEnd();
                Check(s.Contains("name=Intel(R) Example GPU") && s.Contains("PLAY render=1280x720") &&
                      s.Contains("present_fps=60") && !s.Contains("3840x2160") && !s.Contains("private=") &&
                      !body.Contains("Example GPU") && !body.Contains("PLAY render="),"local graphics diagnostics");
            }
            foreach(string name in new[]{"xbox_kernel.log","Setup.log"}){
                using(var r=new StreamReader(z.GetEntry(name).Open())){
                    string s=r.ReadToEnd();
                    Check(s.Contains("[local path]") && !s.Contains("Test Owner") && !s.Contains("example.org") &&
                          !s.Contains("123456") && !s.Contains("server"),"redact private paths and credentials");
                    if(name=="xbox_kernel.log")Check(s.Contains("asset unavailable"),"retain error");
                }
            }
        }
        File.AppendAllText(log,"[AUDIO] L3+R3 audio_ms=53 underruns=3 private log text\n");
        string padZip=Support.CreateReport(home,dir,reports,true,out url);
        body=Uri.UnescapeDataString(url);
        Check(body.Contains("L3+R3 audio_ms=53 underruns=3") && !body.Contains("F1 audio_ms=") &&
              !body.Contains("private log text"),"latest controller diagnostics");
        File.Delete(padZip);
        string empty=Support.CreateReport(reports,reports,reports,false,out url);
        Check(empty!=zip && File.Exists(zip) && Uri.UnescapeDataString(url).Contains("Setup.log unavailable"),"missing logs");
        File.Delete(zip);File.Delete(empty);Directory.Delete(reports);
        File.Delete(log);File.Delete(Path.Combine(home,"private.ini"));Directory.Delete(home);
        File.Delete(Path.Combine(dir,"Setup.log"));
    }
    [STAThread]
    static void Main(){
        string dir=Path.Combine(Path.GetTempPath(),"Evil Dead "+"QA "+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(dir);
        Environment.SetEnvironmentVariable("RECOMP_SAVE_DIR",dir);
        string path=Path.Combine(dir,"EvilDead-Groovy.ini");
        try{
            Reports(dir);
            using(var notices=new Launcher())notices.TestUpdateNotices();
            using(var session=new Launcher())session.TestSessionMenu();
            GraphicsPresets(path);
            ControllerGlyphs(dir);
            WindowControls();
            LauncherTitles();
            Settings cfg=new Settings(false);
            Check(cfg.Track.Choices.Length==1 && cfg.Map==Settings.DefaultMap && cfg.Pages[0][2].Value==1080,"defaults");
            Check(cfg.Commit() && !File.Exists(path),"no save on open");
            Check(cfg.Pages[Settings.Controls][4].Text=="On","fresh vibration");
            Check(cfg.Pages[Settings.Controls][5].Text=="100%" && cfg.Pages[Settings.Controls][6].Text=="Off","mouse defaults");
            string legacyFolder=Path.Combine(dir,"UDATA","5451000b","1A3F1B2E4ADD");
            Directory.CreateDirectory(legacyFolder);
            string legacy=Path.Combine(legacyFolder,"OPTIONS.DAT");
            var oldOptions=new byte[52];
            File.WriteAllBytes(legacy,oldOptions);
            Check(new Settings(true).Pages[Settings.Controls][4].Text=="Off","preserve old vibration off");
            oldOptions[16]=1;
            File.WriteAllBytes(legacy,oldOptions);
            Check(new Settings(true).Pages[Settings.Controls][4].Text=="On","preserve old vibration on");
            File.Delete(legacy);
            Directory.Delete(legacyFolder);
            Directory.Delete(Path.Combine(dir,"UDATA","5451000b"));
            Directory.Delete(Path.Combine(dir,"UDATA"));
            cfg.Music.Step(1);Check(cfg.Commit() && new Settings(false).Music.Value==0,"first write");
            File.WriteAllText(path,"[Groovy]\r\nRenderWidth=2560\r\nFrameRate=85\r\nFovOffset=-7\r\nMasterVolume=78\r\n"+
                "OutputDevice=old-endpoint\r\nButtonMap=bad\r\nUnrelated=Keep\r\n[Other]\r\nCheck=1\r\n");
            cfg=new Settings(true);
            Check(cfg.Pages[0][2].Value==1440 && cfg.Pages[0][3].Value==90 && cfg.Pages[0][5].Value==-7,"legacy display");
            Check(cfg.Pages[2][3].Value==199 && cfg.Map==Settings.DefaultMap,"legacy gain and button map");
            Check(cfg.Pages[Settings.Audio][7].Text=="Ashley","default Ashley voice");
            bool? saved=null;int preview=0;
            var view=new Options(cfg,delegate{preview++;},ok=>saved=ok);
            Click(view,1039,242);
            Click(view,703,425);
            Check(cfg.Pages[0][1].Value==2 && cfg.Pages[0][5].Value==-10,"display pointer");
            Click(view,156,347);Click(view,1042,255);
            view.Down(new Point(710,305));view.Move(new Point(914,305));view.Up(new Point(914,305));
            Check(preview>0 && cfg.Volume.Value==100 && cfg.Track.Value==1,"preview and drag");
            Click(view,1039,515);
            Check(cfg.Pages[Settings.Audio][7].Text=="Ash","voice selector pointer");
            Click(view,787,644);Check(saved==false && !File.ReadAllText(path).Contains("Launcher"),"cancel");
            using(var app=new Launcher()){
                app.ready=true;app.PadInput(0);
                Tap(app,RB,A);Check(app.regen && !app.busy,"Coming Soon stays inactive");
                Tap(app,LB,Y);Check(app.help && !app.regen,"setup help");
                Check(app.Box(Launcher.Hit.Update).Bottom<app.Box(Launcher.Hit.Report).Top &&
                      app.Box(Launcher.Hit.Report).Bottom<app.Box(Launcher.Hit.Dismiss).Top,"support buttons");
                Tap(app,B);Check(!app.help,"help back");
                Tap(app,Start,Down,Down,Right,B);
                Check(new Settings(true).Pages[0][2].Value==1440,"cancel via B");
                Tap(app,Start,Down,Down,Left,Down,Right,Down,Right,Down,Right,
                    RB,Right,RB,Down,Right,Down,Right,Down,Left,Down,Right,Down,Right,
                    RB,Right,Down,Right,Down,Right,Down,Right,Right,Down,Left,Down,Right,Down,Right,Down,Down,A,Right,RB,Right,B,
                    RB,Right,Down,Right,Start);
                cfg=new Settings(true);
                Check(cfg.Pages[0][2].Value==1080 && cfg.Pages[0][3].Value==120 && cfg.Pages[0][4].Value==1 &&
                      cfg.Pages[0][5].Value==-6 && cfg.Pages[1][0].Value==0,"pad display + graphics");
                Check(cfg.Track.Value==1 && cfg.Volume.Value==46 && cfg.Pages[2][3].Value==194 &&
                      cfg.Pages[2][4].Value==1 && cfg.Pages[2][5].Value==0,"pad audio");
                Check(cfg.Pages[Settings.Controls][4].Text=="Off","vibration disabled");
                Check(cfg.Pages[Settings.Controls][5].Text=="105%" && cfg.Pages[Settings.Controls][6].Text=="On","mouse preferences saved");
                Check(cfg.Prompts.Value==2 && cfg.Prompts.Text=="PlayStation","controller prompt preference");
                Check(cfg.Map=="1023456798ABCDEF" && cfg.Pages[3][0].Value==1 && cfg.Pages[3][1].Value==0 && cfg.Pages[3][2].Value==0,"pad remap");
                Check(cfg.Pages[4][0].Value==125 && cfg.Pages[4][1].Value==1,"pad interface");
                DesktopControls();
                string text=File.ReadAllText(path);
                Check(text.Contains("MasterVolume=76") && text.Contains("OutputDevice=old-endpoint") &&
                    text.Contains("Unrelated=Keep") && text.Contains("Check=1"),"preserve other keys");
                Tap(app,X);Check(new Settings(true).Music.Value==0,"quick mute");
                Tap(app,X);Check(new Settings(true).Music.Value==1,"unmute");
                Tap(app,Start,Up,Left,Left,A,Start);
                cfg=new Settings(true);
                Check(cfg.Pages[0][3].Value==60 && cfg.Map=="1023456798ABCDEF" && cfg.Track.Value==1,"per-section reset");
                cfg.Defaults(Settings.Controls);Check(cfg.Commit() && new Settings(true).Map==Settings.DefaultMap,"restore buttons");
                Check(new Settings(true).Pages[Settings.Controls][4].Text=="On","restore vibration");
                Check(new Settings(true).Pages[Settings.Controls][5].Text=="100%" && new Settings(true).Pages[Settings.Controls][6].Text=="Off","restore mouse");
                Tap(app,Start,RB,RB,Up,Up,Up,Up,Left,Start);
                Check(new Settings(true).Pages[Settings.Audio][7].Text=="Ash","voice selector saved");
                Tap(app,Start,RB,RB,Up,Up,Up,Up,Right,B);
                Check(new Settings(true).Pages[Settings.Audio][7].Text=="Ash","voice selector cancelled");
                Tap(app,Start,RB,RB,Up,Up,Up,Up,Up,Right,Start);
                Check(new Settings(true).Pages[2][6].Value==0,"reset offline output endpoint");
                app.ready=false;
                Tap(app,A,Y,Down,A,B,Start,Down,Right,Start);
                Check(new Settings(false).Pages[0][1].Value==2,"both controller browsers return to options");
            }
            bool closed=false;
            var browser=new GameBrowser(false,source=>closed=source==null);
            Check(browser.Selected!=null,"drive list");
            browser.Key(Keys.End);browser.Key(Keys.Home);browser.Key(Keys.Escape);
            Check(closed,"browser exit");
            cfg=new Settings(true);
            Check(cfg.UpdateNotices.Value==1,"default update notifications");
            cfg.UpdateNotices.Step(1);
            Check(cfg.Commit() && new Settings(true).UpdateNotices.Value==0,"save update notification preference");
            Console.WriteLine("PASS window controls, titles, scaling, settings, mouse, Xbox navigation, browser, remapping and profile preservation");
        } finally {
            if(File.Exists(path))File.Delete(path);
            Directory.Delete(dir);
        }
    }
}

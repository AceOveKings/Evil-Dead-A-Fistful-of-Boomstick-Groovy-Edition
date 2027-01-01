using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using System.Collections.Generic;
using System.Reflection;

[assembly: AssemblyTitle("Evil Dead Launcher")]
[assembly: AssemblyDescription("Offline launcher for A Fistful of Boomstick")]
[assembly: AssemblyVersion("1.0.0.13")]

namespace EvilDead {
internal sealed partial class Launcher : Form {
    internal enum Hit { None, Boomstick, Regeneration, Help, Minimize, Maximize, Close, Primary, Secondary, Cancel, Dismiss, Reimport, Options, Sound, Update, Report, Notice }
    readonly string root=AppDomain.CurrentDomain.BaseDirectory;
    Bitmap backdrop;
    int backdropPage=-1;
    readonly Music music;
    Settings settings;
    Options options;
    GameBrowser browser;
    bool padActive;
    bool optionCapture,musicError,started;
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    readonly string data, home;
    internal bool regen, ready, busy, help, drag, cancel, repair;
    internal string status="", error="";
    string stage="", signal="";
    int percent;
    bool quitting;
    Viewport view;
    Hit hover, pressed, selection;
    bool keys;
    Process game;
    IntPtr gameWindow;
    bool playOnly;
    int gameExitCode;
    static readonly int OpenLauncher=RegisterWindowMessage("GroovyEdition.OpenLauncher");
    static readonly int OptionsSaved=RegisterWindowMessage("GroovyEdition.OptionsSaved");
    [STAThread]
    static int Main(string[] args) {
        bool command=args.Length>0 && (args[0]=="--prepare" || args[0]=="--play");
        try {
            RecompLauncher.Configure(command);
        }catch(Exception e){
            if(command)RecompLauncher.Report(e.Message);
            else MessageBox.Show(e.Message,"Evil Dead Launcher");
            return 21;
        }
        bool first;
        using(var mutex=new Mutex(true,@"Local\EvilDeadBoomstickLauncher1",out first)){
            if(!first){
                if(command){
                    RecompLauncher.Report("Close the other Evil Dead Launcher or game session and try again.");
                    return 22;
                }
                IntPtr w=FindWindow(null,"Evil Dead Launcher");
                if(w!=IntPtr.Zero){if(IsIconic(w))ShowWindow(w,9);SetForegroundWindow(w);}
                return 0;
            }
            if(command)return RecompLauncher.Run(args);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var app=new Launcher();
            if(args.Length==1 && args[0]=="--updated")app.status="Update installed. "+Support.Version;
            if(args.Length==1 && args[0]=="--update-failed")app.error="Update failed. Close any open game files and try again.";
            Application.Run(app);
            return 0;
        }
    }

    internal Launcher(){
        data=Path.Combine(root,"Data");home=RecompLauncher.Home;
        Text="Evil Dead Launcher"; Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        AutoScaleMode=AutoScaleMode.None;
        FormBorderStyle=FormBorderStyle.None;
        BackColor=Color.FromArgb(10,10,12);
        StartPosition=FormStartPosition.Manual;
        DoubleBuffered=true; ResizeRedraw=true; KeyPreview=true; AllowDrop=true;
        Rectangle screen=Screen.FromPoint(Cursor.Position).WorkingArea;
        float scale;
        using(var g=Graphics.FromHwnd(IntPtr.Zero))
            scale=Math.Min(Math.Min((screen.Width-24f)/Art.W,(screen.Height-24f)/Art.H),Math.Max(1,g.DpiX/96f));
        ClientSize=new Size((int)Math.Round(Art.W*scale),(int)Math.Round(Art.H*scale));
        Location=new Point(screen.X+(screen.Width-Width)/2,screen.Y+(screen.Height-Height)/2);
        view=new Viewport(ClientSize);
        ClientSizeChanged+=(s,e)=>{
            if(ClientSize.Width>0 && ClientSize.Height>0)view=new Viewport(ClientSize);
        };
        CheckInstalled();
        music=new Music(root);
        settings=new Settings(ready);
        timer.Interval=48;timer.Tick+=(s,e)=>Poll();
        Shown+=(s,e)=>{started=true;timer.Start();PreviewMusic();};
        Resize+=(s,e)=>{if(started)PreviewMusic();};
        FormClosed+=(s,e)=>{
            started=false;
            timer.Dispose();music.Dispose();
            if(game!=null)game.Dispose();
        };
    }

    protected override void Dispose(bool disposing){
        if(disposing && backdrop!=null){backdrop.Dispose();backdrop=null;}
        base.Dispose(disposing);
    }

    void ToggleMaximize(){
        if(WindowState==FormWindowState.Maximized){
            WindowState=FormWindowState.Normal;
        }else{
            // Borderless windows otherwise cover the taskbar. Windows expects
            // maximized bounds relative to the current monitor's origin.
            var screen=Screen.FromHandle(Handle);
            var area=screen.WorkingArea;
            area.Offset(-screen.Bounds.X,-screen.Bounds.Y);
            MaximizedBounds=area;
            WindowState=FormWindowState.Maximized;
        }
        Invalidate();
    }

    protected override void WndProc(ref Message m){
        const int WM_NCHITTEST=0x84, WM_NCLBUTTONDBLCLK=0xA3, HTCAPTION=2, HTCLIENT=1;
        if(OpenLauncher!=0 && m.Msg==OpenLauncher){
            if(IsGameWindow(m.WParam)){
                gameWindow=m.WParam;
                prev=-1;
                if(!Visible){
                    ReadProfile();ClearFocus();
                    help=regen=false;
                    // A stick shortcut supplies the pad family for the first
                    // frame, before the next controller poll. F1 sends zero.
                    long kind=m.LParam.ToInt64();
                    padActive=kind==Controller.Xbox || kind==Controller.DualShock || kind==Controller.DualSense;
                    if(padActive)controllerKind=(int)kind;
                    selection=Hit.Primary;
                    keys=true;
                    Show();
                }
                if(WindowState==FormWindowState.Minimized)WindowState=FormWindowState.Normal;
                Activate();
                Invalidate();
            }
            return;
        }
        if(m.Msg==WM_NCLBUTTONDBLCLK && m.WParam==(IntPtr)HTCAPTION){
            ToggleMaximize();
            return;
        }
        base.WndProc(ref m);
        // Let Windows drag the unused parts of the title bar. Tabs and buttons
        // remain client controls, including while the Options page is open.
        if(m.Msg==WM_NCHITTEST && m.Result==(IntPtr)HTCLIENT && view.Scale>0 &&
           !help && !drag && browser==null && !Capture){
            int xy=unchecked((int)m.LParam.ToInt64());
            Point pt=Local(PointToClient(new Point((short)xy,(short)(xy>>16))));
            if(pt.Y<view.Frame.Top+Art.HeaderHeight && At(pt)==Hit.None)
                m.Result=(IntPtr)HTCAPTION;
        }
    }

    bool MusicOn {get{return settings.Music.Value==1 && settings.Volume.Value>0;}}
    void PreviewMusic(){
        if(!started)return;
        if(game!=null || WindowState==FormWindowState.Minimized){music.Stop();return;}
        music.Set(settings.Track.Value, MusicOn?settings.Volume.Value:0);
    }
    void ReadProfile(){
        settings=new Settings(ready);
        PreviewMusic();
    }
    void Sound(){
        if(settings.Volume.Value==0){
            settings.Volume.Value=settings.Volume.Default;
            settings.Music.Value=1;
        }else settings.Music.Step(1);
        PreviewMusic();
        if(options==null && !settings.Commit())status="Could not save the launcher volume";
        Invalidate();
    }
    void EndOptions(bool apply){
        bool notify=apply && settings.Changed && IsGameWindow(gameWindow);
        if(apply && !settings.Commit()){
            options.Error="Could not save settings. Check that the profile folder is writable.";
            Invalidate();return;
        }
        if(notify && (OptionsSaved==0 || !PostMessage(gameWindow,OptionsSaved,Handle,IntPtr.Zero)))
            status="Settings saved. Restart the game to apply them.";
        options=null;optionCapture=false;
        ReadProfile();
        if(settings.UpdateNotices.Value==0){availableTag="";nextCheck=DateTime.MinValue;}
        ClearFocus();Invalidate();
    }
    internal void CheckInstalled(){
        ready=false;repair=false;
        string marker=Path.Combine(home,"installation.tsv");
        if(!File.Exists(marker))return;
        try {
            int count=0;
            using(var f=File.OpenText(marker)){
                if(f.ReadLine()!="Boomstick offline v1")throw new InvalidDataException();
                string s;
                while((s=f.ReadLine())!=null){
                    var c=s.Split('\t');
                    string path=Path.GetFullPath(Path.Combine(home,c[0]));
                    if(c.Length!=3 || !path.StartsWith(home+"\\",StringComparison.OrdinalIgnoreCase)
                       || new FileInfo(path).Length!=long.Parse(c[1])) throw new InvalidDataException();
                    ++count;
                }
            }
            if(count<891 || !File.Exists(GameExe) || !File.Exists(Path.Combine(home,@"game\Default.xbe")))
                throw new InvalidDataException();
            ready=true;
            PadArt.Load(home);
        } catch(Exception){
            repair=true;error="Game files are missing or incomplete. Import your disc again to repair them.";
        }
    }

    string GameExe {get {return RecompLauncher.GameExe;}}
    bool playable {get{return ready && !repair;}}
    internal Rectangle Box(Hit h){
        int right=view.Frame.Right, top=view.Frame.Top+18;
        switch(h){
            case Hit.Boomstick:case Hit.Regeneration:
                var tab=Art.TabRect(h==Hit.Boomstick?0:1);
                tab.Offset(view.Frame.Location);
                return tab;
            case Hit.Minimize:return new Rectangle(right-151,top,45,46);
            case Hit.Maximize:return new Rectangle(right-106,top,45,46);
            case Hit.Close:return new Rectangle(right-61,top,45,46);
            case Hit.Help:return new Rectangle(right-205,top,42,46);
            case Hit.Options:return new Rectangle(right-367,top,117,46);
            case Hit.Sound:return new Rectangle(right-250,top,45,46);
            case Hit.Primary:return new Rectangle(61,489,201,56);
            case Hit.Secondary:return new Rectangle(278,489,205,56);
            case Hit.Notice:return new Rectangle(61,563,422,44);
            case Hit.Cancel:return new Rectangle(61,546,134,43);
            case Hit.Reimport:return new Rectangle(659,206,205,46);
            case Hit.Update:return new Rectangle(659,319,205,46);
            case Hit.Report:return new Rectangle(659,game!=null?319:425,205,46);
            case Hit.Dismiss:return game!=null?new Rectangle(659,425,205,46):new Rectangle(709,538,155,46);
            default:return Rectangle.Empty;
        }
    }
    IEnumerable<Hit> Actions(){
        if(help){
            yield return Hit.Dismiss;
            if(game==null){
                if(ready&&!regen)yield return Hit.Reimport;
                yield return Hit.Update;
            }
            yield return Hit.Report;
            yield break;
        }
        if(options==null && !regen){
            if(!busy) {yield return Hit.Primary;yield return Hit.Secondary;}
            else if(!cancel)yield return Hit.Cancel;
        }
        if(options==null && !busy){
            if(ShowNotice)yield return Hit.Notice;
            yield return Hit.Boomstick;
            yield return Hit.Regeneration;
            yield return Hit.Options;yield return Hit.Help;
        }
        yield return Hit.Sound;
        yield return Hit.Minimize;yield return Hit.Maximize;yield return Hit.Close;
    }
    Hit At(Point p){
        if(drag)return Hit.None;
        foreach(Hit h in Actions())if(Box(h).Contains(p))return h;
        return Hit.None;
    }
    Point Local(Point p){return view.Local(p);}
    bool Hot(Hit h){return (hover==h&&!keys) || Focus(h);}
    bool Focus(Hit h){return keys && selection==h;}
    void Button(Graphics g,Hit h,string text,string symbol,bool primary){
        var r=Box(h);
        if(pressed==h)r.Offset(0,1);
        Art.Action(g,r,text,symbol,primary,Hot(h),Focus(h));
    }
    protected override void OnPaint(PaintEventArgs e){
        var g=e.Graphics;
        Art.Quality(g);
        Draw(g);
    }
    internal void Draw(Graphics g){
        PadArt.Select(settings.Prompts.Value,controllerKind);
        int page=options!=null?2:regen?1:0;
        if(backdrop==null || backdropPage!=page || backdrop.Size!=view.Pixels){
            if(backdrop!=null)backdrop.Dispose();
            backdrop=Art.Background(view,regen,options!=null);
            backdropPage=page;
        }
        g.DrawImageUnscaled(backdrop,0,0);
        view.Apply(g);
        Art.Chrome(g,Box(Hit.Sound),MusicOn?"music":"mute",Hot(Hit.Sound));
        Art.Chrome(g,Box(Hit.Minimize),"minus",Hot(Hit.Minimize));
        Art.Chrome(g,Box(Hit.Maximize),WindowState==FormWindowState.Maximized?"restore":"maximize",Hot(Hit.Maximize));
        Art.Chrome(g,Box(Hit.Close),"exit",Hot(Hit.Close));
        if(options!=null){
            options.Draw(g,musicError,padActive);
            return;
        }
        foreach(var h in new[]{Hit.Boomstick,Hit.Regeneration}){
            if(Hot(h) && !busy){
                var r=Box(h);
                Art.Fill(g,Color.FromArgb(18,Color.White),r.X,r.Y,r.Width,r.Height);
                Art.Line(g,Art.Paper,1,r.X,r.Bottom-1,r.Right,r.Bottom-1);
            }
        }
        if(!busy){
            Art.OptionsButton(g,Box(Hit.Options),Hot(Hit.Options));
            Art.Chrome(g,Box(Hit.Help),"help",Hot(Hit.Help));
        }
        if(regen){
            Art.Status(g,"Evil Dead Regeneration",false);
        }else if(game!=null){
            Art.Text(g,padActive?"Adjust your settings or report a bug.":"Press O to open Options.",59,411,453,68,16,Art.RGB(0xe3dfd7),false);
            Button(g,Hit.Primary,"Resume Game","play",true);
            Button(g,Hit.Secondary,"Report a bug","",false);
            Art.Status(g,status!=""?status:padActive?"Game in progress":"Press Esc or F1 to resume",true);
        }else if(busy){
            Art.Text(g,cancel?"Stopping…":stage,59,438,382,42,18,Art.Paper,true);
            Art.Text(g,percent+"%",429,438,60,42,17,Art.Paper,true,true);
            Art.Fill(g,Art.RGB(0x494445),61,496,422,6);
            Art.Fill(g,Art.Accent,61,496,422*percent/100f,6);
            if(!cancel)Button(g,Hit.Cancel,"Cancel","",false);
            Art.Status(g,updating?"Leave the launcher open while the update runs.":"Please leave the launcher open while setup runs.",false);
        }else{
            string sub=playable?"Your copy is installed and ready to play.":
                ShowNotice?"Choose or drop your Xbox ISO or game folder.":"Choose your Xbox disc image or extracted game folder.";
            if(error!="")sub=error;
            Art.Text(g,sub,59,411,453,68,16,error!=""?Art.RGB(0xffb599):Art.RGB(0xe3dfd7),false);
            Button(g,Hit.Primary,playable?"Play Game":"Select ISO",playable?"play":"iso",true);
            Button(g,Hit.Secondary,playable?"Verify Files":"Select Folder",playable?"check":"folder",false);
            if(!playable && !ShowNotice)Art.Text(g,"Or drop your ISO or folder here",59,555,459,38,14,Art.Dim);
            Art.Status(g,status!=""?status:(playable?"Installed":"Game files required"),playable);
        }
        if(ShowNotice)Art.UpdateNotice(g,Box(Hit.Notice),availableTag,Hot(Hit.Notice),Focus(Hit.Notice));
        if(padActive && browser==null && !help && !drag){
            if(busy){
                PadArt.Hint(g,821,664,PadButton.B,"Cancel");
                PadArt.Hint(g,939,664,PadButton.X,"Music");
            }else {
                PadArt.Hint(g,429,664,PadButton.LB,"");PadArt.Hint(g,470,664,PadButton.RB,"Game");
                PadArt.Hint(g,588,664,PadButton.A,"Select");PadArt.Hint(g,685,664,PadButton.X,"Music");
                PadArt.Hint(g,785,664,PadButton.Y,game!=null?"Report":"Help");PadArt.Hint(g,889,664,PadButton.Start,"Options");
            }
        }else Art.Version(g);
        if(browser!=null)browser.Draw(g);
        if(help||drag){
            Art.Panel(g,drag,updateTag,supportStatus,game!=null,padActive);
            if(!drag){
                Button(g,Hit.Dismiss,"Back","back",game==null);
                if(game==null){
                    if(ready&&!regen)Button(g,Hit.Reimport,"Import again","back",false);
                    string action=updateTag!=""?"Install & restart":requestedCheck?"Checking…":
                        CanReview && RecompLauncher.Storage==null?"View update":"Check for updates";
                    Button(g,Hit.Update,action,"",false);
                }
                Button(g,Hit.Report,"Report a bug","",game!=null);
            }
        }
    }

    internal void ActivateHit(Hit h){
        if(h==Hit.Notice && !ShowNotice)return;
        if(game!=null && (h==Hit.Reimport || h==Hit.Update || h==Hit.Cancel))return;
        if(browser!=null || drag || (help && h!=Hit.Dismiss && h!=Hit.Reimport && h!=Hit.Update && h!=Hit.Report))return;
        if(options!=null && h!=Hit.Sound && h!=Hit.Minimize && h!=Hit.Maximize && h!=Hit.Close)return;
        if(h==Hit.Maximize){
            hover=pressed=Hit.None;Cursor=Cursors.Default;
            ToggleMaximize();return;
        }
        ClearFocus();
        switch(h){
        case Hit.Minimize:WindowState=FormWindowState.Minimized;break;
        case Hit.Close:Close();break;
        case Hit.Cancel:Stop();break;
        case Hit.Sound:Sound();return;
        default:
            if(busy)return;
            switch(h){
            case Hit.Options:
                ReadProfile();
                options=new Options(settings,PreviewMusic,EndOptions);
                break;
            case Hit.Notice:
            case Hit.Help:
                updateTag=supportStatus="";help=true;requestedCheck=false;
                if(game==null && CanReview)InspectUpdate();
                if(game!=null && padActive){selection=Hit.Report;keys=true;}
                break;
            case Hit.Report:if(help){requestedCheck=false;ReportBug();}break;
            case Hit.Update:if(help)CheckUpdate();break;
            case Hit.Reimport:help=false;repair=true;error="";status="Select your original files to replace the installation.";break;
            case Hit.Dismiss:help=requestedCheck=false;updateTag=supportStatus="";break;
            case Hit.Regeneration:regen=true;break;
            case Hit.Boomstick:regen=false;break;
            case Hit.Primary:
                if(game!=null)ReturnToGame();
                else if(!regen){if(playable)Play();else Choose(false);}
                break;
            case Hit.Secondary:
                if(game!=null){help=true;ReportBug();}
                else if(!regen){if(playable)Run(null);else Choose(true);}
                break;
            }
            break;
        }
        Invalidate();
    }
    void ClearFocus(){
        hover=pressed=selection=Hit.None;keys=false;Cursor=Cursors.Default;
    }
    void Choose(bool folder){
        if(padActive){
            browser=new GameBrowser(folder,delegate(string path){
                browser=null;ClearFocus();
                if(path!=null)Run(path);
                else FocusPad();
                Invalidate();
            });
        }else if(folder) {
            string path=Folder.Choose(this);
            if(!String.IsNullOrEmpty(path))Run(path);
        } else {
            using(var pick=new OpenFileDialog()){
                pick.Title="Select A Fistful of Boomstick for Xbox";
                pick.Filter="Xbox disc image (*.iso, *.xiso)|*.iso;*.xiso|Xbox executable (Default.xbe)|Default.xbe";
                pick.CheckFileExists=true;pick.RestoreDirectory=true;
                if(pick.ShowDialog(this)==DialogResult.OK)Run(pick.FileName);
            }
        }
    }
    void Play(){
        if(game!=null)return;
        CheckInstalled();
        if(!playable)return;
        try {
            music.Stop();
            StartSession();
            Hide();
        }catch(Exception){PreviewMusic();error="Could not start the game. Check your files or try importing again.";}
    }
    void StartSession(){
        var info=new ProcessStartInfo(GameExe){WorkingDirectory=home,UseShellExecute=false};
        info.EnvironmentVariables["BOOMSTICK_LAUNCHER_WINDOW"]=Handle.ToInt64().ToString(System.Globalization.CultureInfo.InvariantCulture);
        supportStatus=updateTag=status="";
        game=Process.Start(info);
    }
    // RecompLauncher starts straight in the game. Pump the same hidden launcher
    // window while it runs and pass the game's exit code back to the library.
    internal static int PlayManaged(){
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        using(var app=new Launcher()){
            app.playOnly=true;
            app.StartSession();
            app.timer.Start();
            Application.Run();
            return app.gameExitCode;
        }
    }
    bool IsGameWindow(IntPtr window){
        int owner;
        return game!=null && window!=IntPtr.Zero && !game.HasExited &&
               GetWindowThreadProcessId(window,out owner)!=0 && owner==game.Id;
    }
    void ReturnToGame(){
        if(IsGameWindow(gameWindow)){
            if(IsIconic(gameWindow))ShowWindow(gameWindow,9);
            SetForegroundWindow(gameWindow);
        }
        options=null;optionCapture=help=regen=false;
        ClearFocus();
        Hide();
    }
    internal static string Quote(string path){
        // Windows command line argument quoting for a root directory such as D:\.
        return "\""+path+new string('\\',path.Length-path.TrimEnd('\\').Length)+"\"";
    }
    void Later(Action action){
        if(!IsDisposed && IsHandleCreated)BeginInvoke(action);
    }
    internal void Run(string input){
        if(busy||regen||game!=null||options!=null)return;
        busy=true;cancel=false;error=status="";percent=0;
        stage=input==null?"Checking installed files":"Checking the game disc";
        Invalidate();
        ThreadPool.QueueUserWorkItem(delegate {
            int result=1;string message="";
            try{
                var info=RecompLauncher.Worker(input==null?"--verify":"--install "+Quote(input));
                using(var p=Process.Start(info)){
                    string flag=Path.Combine(RecompLauncher.Storage??data,"cancel-"+p.Id);
                    Later(delegate{signal=flag;if(cancel)Stop();});
                    string line;
                    while((line=p.StandardOutput.ReadLine())!=null){
                        var parts=line.Split(new[]{'|'},3);
                        if(parts.Length==3 && parts[0]=="STEP"){
                            int value;
                            if(Int32.TryParse(parts[1],out value))
                                Later(delegate{percent=Math.Min(100,Math.Max(0,value));stage=parts[2];Invalidate();});
                        }else if(line.StartsWith("ERROR|"))message=line.Substring(6);
                    }
                    p.WaitForExit();result=p.ExitCode;
                }
            }catch(Exception){message="Extract the entire launcher ZIP to a writable folder before running setup.";}
            Later(delegate{
                signal="";busy=cancel=false;ClearFocus();CheckInstalled();
                if(result==2)status="Cancelled";
                else if(result!=0){
                    error=message==""?"Setup failed. Check Setup.log and the extracted launcher files.":message;
                    if(input==null)repair=true;
                    status="Setup needs attention";
                }else if(ready)status=input==null?"All files verified":"Installed";
                else error="Installation incomplete. Please try again.";
                Invalidate();
                if(quitting)Close();
                else {ReadProfile();if(padActive)FocusPad();}
            });
        });
    }
    void Stop(){
        if(!busy)return;
        cancel=true;Invalidate();
        if(signal!="")try{File.WriteAllText(signal,"cancel");}catch(Exception){cancel=false;}
    }
    protected override void OnFormClosing(FormClosingEventArgs e){
        if(game!=null && e.CloseReason==CloseReason.UserClosing){
            e.Cancel=true;
            ReturnToGame();
        }
        if(busy && e.CloseReason==CloseReason.UserClosing){e.Cancel=true;quitting=true;Stop();}
        base.OnFormClosing(e);
    }

    protected override void OnMouseMove(MouseEventArgs e){
        Point pt=Local(e.Location);
        padActive=false;
        if(browser!=null){
            Cursor=browser.Move(pt)?Cursors.Hand:Cursors.Default;
            Invalidate();base.OnMouseMove(e);return;
        }
        Hit next=At(pt);
        if(options!=null){
            hover=next;
            Cursor=options.Move(pt)||next!=Hit.None?Cursors.Hand:Cursors.Default;
            Invalidate();base.OnMouseMove(e);return;
        }
        if(next!=hover||keys){hover=next; keys=false; Cursor=hover==Hit.None?Cursors.Default:Cursors.Hand;Invalidate();}
        base.OnMouseMove(e);
    }
    protected override void OnMouseLeave(EventArgs e){
        hover=Hit.None;if(options!=null&&!optionCapture)options.ClearPointer();
        Invalidate();base.OnMouseLeave(e);
    }
    protected override void OnDeactivate(EventArgs e){
        if(options!=null && options.Listening){options.CancelCapture();Invalidate();}
        base.OnDeactivate(e);
    }
    protected override void OnMouseDown(MouseEventArgs e){
        if(options!=null && options.Listening){
            int code=e.Button==MouseButtons.Left?1:e.Button==MouseButtons.Right?2:
                e.Button==MouseButtons.Middle?4:e.Button==MouseButtons.XButton1?5:
                e.Button==MouseButtons.XButton2?6:0;
            if(code!=0)options.CaptureKey(code);
            Invalidate();return;
        }
        if(e.Button!=MouseButtons.Left)return;
        Point pt=Local(e.Location);
        padActive=false;
        if(browser!=null){browser.Down(pt);Capture=true;return;}
        if(options!=null && pt.Y>=view.Frame.Top+Art.HeaderHeight){
            optionCapture=true;Capture=true;options.Down(pt);Invalidate();return;
        }
        pressed=At(pt);keys=false;
        Capture=true;Invalidate();
    }
    protected override void OnMouseUp(MouseEventArgs e){
        if(e.Button!=MouseButtons.Left)return;
        if(browser!=null){Capture=false;browser.Release(Local(e.Location));Invalidate();return;}
        if(optionCapture && options!=null){
            optionCapture=false;Capture=false;options.Up(Local(e.Location));Invalidate();return;
        }
        Capture=false;
        var key=pressed;pressed=Hit.None;Invalidate();
        if(key!=Hit.None && key==At(Local(e.Location)))ActivateHit(key);
    }
    protected override void OnMouseWheel(MouseEventArgs e){
        if(options!=null && options.Listening){
            if(e.Delta!=0)options.CaptureKey(e.Delta>0?DesktopBindings.WheelUp:DesktopBindings.WheelDown);
            Invalidate();return;
        }
        if(browser!=null){browser.Key(e.Delta>0?Keys.Up:Keys.Down);Invalidate();}
        base.OnMouseWheel(e);
    }
    protected override void OnMouseCaptureChanged(EventArgs e){
        if(!Capture && optionCapture){optionCapture=false;if(options!=null)options.ClearPointer();}
        base.OnMouseCaptureChanged(e);
    }
    protected override void OnDragEnter(DragEventArgs e){
        if(!busy && !help && !regen && options==null && browser==null && game==null && e.Data.GetDataPresent(DataFormats.FileDrop)){
            string[] names=(string[])e.Data.GetData(DataFormats.FileDrop);
            if(names.Length==1 && (Directory.Exists(names[0]) || File.Exists(names[0]))){
                e.Effect=DragDropEffects.Copy;drag=true;Invalidate();
            }
        }
    }
    protected override void OnDragLeave(EventArgs e){drag=false;Invalidate();}
    protected override void OnDragDrop(DragEventArgs e){
        bool use=drag;drag=false;ClearFocus();Invalidate();
        if(use)Run(((string[])e.Data.GetData(DataFormats.FileDrop))[0]);
    }
    Hit First(){foreach(var h in Actions())return h;return Hit.None;}
    void Back(){
        if(help)ActivateHit(Hit.Dismiss);
        else if(busy)Stop();
        else if(regen)ActivateHit(Hit.Boomstick);
        else if(game!=null)ReturnToGame();
        else if(ready && repair){repair=false;CheckInstalled();status=error="";Invalidate();}
        else { ClearFocus();Invalidate(); }
    }
    void Next(int move){
        var choices=new List<Hit>(Actions());
        int index=keys?choices.IndexOf(selection):-1;
        selection=choices[(index<0?(move<0?choices.Count-1:0):(index+move+choices.Count)%choices.Count)];
        hover=Hit.None;keys=true;Invalidate();
    }
    protected override bool ProcessCmdKey(ref Message m,Keys k){
        padActive=false;
        if(k==(Keys.Alt|Keys.F4))return base.ProcessCmdKey(ref m,k);
        if(options!=null && options.Listening){
            if((m.LParam.ToInt64() & (1L<<30))==0)options.CaptureKey((int)(k&Keys.KeyCode));
            Invalidate();return true;
        }
        if(k==(Keys.Alt|Keys.Enter)){ActivateHit(Hit.Maximize);return true;}
        if(browser!=null){browser.Key(k);Invalidate();return true;}
        if(k==Keys.M && !drag && !help){Sound();return true;}
        if(options!=null){
            options.Key(k);Invalidate();return true;
        }
        switch(k){
            case Keys.O:ActivateHit(Hit.Options);return true;
            case Keys.Tab:case Keys.Right:case Keys.Down:Next(1);return true;
            case Keys.Shift|Keys.Tab:case Keys.Up:case Keys.Left:Next(-1);return true;
            case Keys.Enter:case Keys.Space:
                if(keys || (!busy && (!regen || help))) ActivateHit(keys?selection:First());return true;
            case Keys.Escape:Back();return true;
            case Keys.F1:
                if(game==null)ActivateHit(Hit.Help);
                else if((m.LParam.ToInt64() & (1L<<30))==0)ReturnToGame();
                return true;
            case Keys.Control|Keys.Tab:ActivateHit(regen?Hit.Boomstick:Hit.Regeneration);return true;
        }
        return base.ProcessCmdKey(ref m,k);
    }
    [DllImport("user32.dll")]static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern int RegisterWindowMessage(string name);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern bool PostMessage(IntPtr window,int message,IntPtr wParam,IntPtr lParam);
    [DllImport("user32.dll")]static extern int GetWindowThreadProcessId(IntPtr window,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")]static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")]static extern bool ShowWindow(IntPtr h,int n);
    int controllerKind,prev=-1,held;
    void FocusPad(){
        padActive=true;hover=Hit.None;
        if(options!=null)options.PadFocus();
        else if(browser==null && !keys && !busy){
            selection=help?Hit.Dismiss:regen?Hit.Regeneration:Hit.Primary;keys=true;
        }
    }
    void Poll(){
        PollUpdates();
        if(music.Failed!=musicError){musicError=music.Failed;Invalidate();}
        if(game!=null && game.HasExited){
            gameExitCode=game.ExitCode;
            game.Dispose();game=null;gameWindow=IntPtr.Zero;prev=-1;
            if(playOnly){Close();Application.ExitThread();return;}
            if(gameExitCode!=0)error="The game closed unexpectedly. Verify your files before trying again.";
            status="";
            if(options==null)ReadProfile();
            Show();Activate();Invalidate();return;
        }
        if(game!=null && !Visible)return;
        if(!ContainsFocus||!Enabled||drag||Capture){prev=-1;return;}
        Controller.Pad pad;
        int kind=Controller.Poll(out pad);
        if(kind!=controllerKind){controllerKind=kind;Invalidate();}
        if(kind==0){
            prev=-1;
            if(padActive){padActive=false;ClearFocus();Invalidate();}
            return;
        }
        int mask=pad.Buttons;
        int x=pad.X,y=pad.Y;
        if(Math.Abs(x)>Math.Abs(y)){
            if(x>17500)mask|=8;if(x< -17500)mask|=4;
        }else{
            if(y>17500)mask|=1;if(y< -17500)mask|=2;
        }
        PadInput(mask);
    }
    // Process one logical XInput sample. Held input cannot cross a focus change.
    internal void PadInput(int mask){
        int fresh=mask&~prev;
        int direction=mask&15;
        if(prev<0){
            held=0;
            if(!keys && !padActive && mask==0){FocusPad();Invalidate();}
        }else if(direction==0 || (prev&15)!=direction)held=0;
        else if((mask&~15)==0 && ++held>=8 && held%2==0 &&
                (browser!=null || (direction&3)!=0 || (options!=null && options.CanRepeat)))fresh=direction;
        prev=mask;
        if(fresh==0)return;
        FocusPad();
        Keys key=Keys.None;
        if((fresh&0x100)!=0)key=Keys.PageUp;
        else if((fresh&0x200)!=0)key=Keys.PageDown;
        else if((fresh&0x2000)!=0)key=Keys.Escape;
        else if((fresh&0x1000)!=0)key=Keys.Enter;
        else if((fresh&0x10)!=0)key=Keys.Control|Keys.Enter;
        else if((fresh&0x8000)!=0)key=Keys.Y;
        else if((fresh&1)!=0)key=Keys.Up;
        else if((fresh&2)!=0)key=Keys.Down;
        else if((fresh&4)!=0)key=Keys.Left;
        else if((fresh&8)!=0)key=Keys.Right;
        if(options!=null && options.Listening){
            if(key==Keys.Escape)options.CancelCapture();
        }
        else if(browser!=null)browser.Key(key);
        else if((fresh&0x4000)!=0 && !help)Sound();
        else if(options!=null)options.Key(key);
        else if(key==(Keys.Control|Keys.Enter))ActivateHit(Hit.Options);
        else if(key==Keys.Y)ActivateHit(help?Hit.Dismiss:Hit.Help);
        else if(key==Keys.PageUp)ActivateHit(Hit.Boomstick);
        else if(key==Keys.PageDown)ActivateHit(Hit.Regeneration);
        else if(key==Keys.Escape)Back();
        else if(key==Keys.Enter && keys)ActivateHit(selection);
        else if(key==Keys.Left||key==Keys.Up)Next(-1);
        else if(key==Keys.Right||key==Keys.Down)Next(1);
        if(!IsDisposed){FocusPad();Invalidate();}
    }
}
}

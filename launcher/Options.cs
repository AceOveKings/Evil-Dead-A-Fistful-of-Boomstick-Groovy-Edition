using System;
using System.Drawing;
using System.Windows.Forms;

namespace EvilDead {
internal sealed class Options {
    const int None=-100, Reset=-1, Cancel=-2, Save=-3, Nav=-10;
    int ButtonRow {get{return model.Pages[Settings.Controls].Length;}}
    const int X=350, Right=1062, Height=51, Top=177, SliderX=703, SliderLength=211;
    static readonly string[] symbols={"display","graphics","music","controls","interface"};
    readonly Settings model;
    readonly Action preview;
    readonly Action<bool> close;
    int page,selected,pressed=None,hot=None;
    bool mapping,keyboard;
    DesktopEditor desktop;
    bool Editing {get{return mapping || desktop!=null;}}
    internal bool Listening {get{return desktop!=null && desktop.Listening;}}
    internal void CancelCapture(){if(Listening)desktop.CancelCapture();}
    internal void CaptureKey(int key){if(Listening)desktop.CaptureKey(key);}
    internal string Error="";
    internal bool CanRepeat {get{var r=Row(selected);return r!=null && r.Slider;}}
    internal void PadFocus(){keyboard=true;hot=None;}
    internal Options(Settings settings,Action previewMusic,Action<bool> finish){
        model=settings;preview=previewMusic;close=finish;
    }
    Setting[] Rows {get{return model.Pages[page];}}
    int Count {get{return mapping?16:Rows.Length+(page==Settings.Controls?2:0);}}
    Setting Row(int i){return !mapping && i>=0 && i<Rows.Length?Rows[i]:null;}
    internal static Rectangle ActionBox(int id){
        switch(id){
            case Reset:return new Rectangle(55,622,220,48);
            case Cancel:return new Rectangle(690,622,150,48);
            case Save:return new Rectangle(859,622,203,48);
        }
        return Rectangle.Empty;
    }
    Rectangle Box(int id){
        if(id<=Reset && id>=Save)return ActionBox(id);
        if(id>=Nav && id<Nav+Settings.Categories.Length)
            return new Rectangle(53,211+58*(id-Nav),225,51);
        if(id<0 || id>=Count)return Rectangle.Empty;
        if(mapping)return new Rectangle(X+(id/8)*366,191+(id%8)*43,346,42);
        int rowHeight=Math.Min(Height,(540-Top)/Count);
        return new Rectangle(X,Top+id*rowHeight,Right-X,rowHeight-1);
    }
    int At(Point p){
        for(int i=0;i<Count;i++)if(Box(i).Contains(p))return i;
        if(!mapping)for(int i=0;i<Settings.Categories.Length;i++)if(Box(Nav+i).Contains(p))return Nav+i;
        for(int i=Save;i<=Reset;i++)if((!mapping||i!=Cancel) && Box(i).Contains(p))return i;
        return None;
    }
    bool Active(int id){return desktop!=null?desktop.Active(id):(keyboard?selected:hot)==id;}
    void ActionButton(Graphics g,int id,string label,bool primary){
        Art.Action(g,Box(id),label,primary?"check":"",primary,Active(id),keyboard&&Active(id));
    }
    internal void Draw(Graphics g,bool audioError,bool padActive){
        for(int i=0;i<Settings.Categories.Length;i++){
            Rectangle r=Box(Nav+i);
            Color c=page==i || Active(Nav+i)?Art.Paper:Art.Dim;
            if(i==page){
                Art.Gradient(g,r,Art.Fade(Art.Accent,59),Art.Fade(Art.Accent,5),false);
                Art.Fill(g,Art.Accent,r.Left,r.Top,3,r.Height);
            }else if(Active(Nav+i))Art.Fill(g,Art.Fade(Art.Paper,13),r.X,r.Y,r.Width,r.Height);
            Art.Glyph(g,symbols[i],r.Left+31,r.Top+26,page==i?Art.RGB(0xff6953):c);
            Art.Text(g,Settings.Categories[i],r.X+58,r.Y,r.Width-64,r.Height,19,c,true);
        }
        Art.Text(g,desktop!=null?"Keyboard & mouse":mapping?"Controller bindings":Settings.Categories[page],X-2,Editing?94:111,445,54,30,Art.Paper,true);
        if(model.Changed)Art.Text(g,"Unsaved changes",881,Editing?100:119,212,44,15,Art.RGB(0xf3b977),true,true);
        if(desktop!=null){
            desktop.Draw(g);
            ActionButton(g,Reset,"Reset bindings",false);
            ActionButton(g,Save,"Done",true);
            Art.Text(g,"Tab    Switch group      Esc    Back",326,623,355,45,14,Art.Dim);
            return;
        }
        if(mapping)for(int i=0;i<Count;i+=8){
            var column=Box(i);
            Art.Text(g,"Original",column.X,154,156,30,14,Art.Dim,true,true);
            Art.Text(g,"Assigned",column.Right-177,154,157,30,14,Art.Dim,true,true);
            Art.Line(g,Art.Fade(Art.Paper,54),1,column.Left,187,column.Right,187);
        }
        for(int i=0;i<Count;i++){
            var r=Box(i);var row=Row(i);
            bool highlight=Active(i);
            int y=r.Top+r.Height/2;
            if(highlight){
                Art.Gradient(g,r,Art.Fade(Art.Paper,26),Art.Fade(Art.Paper,10),false);
                Art.Fill(g,Art.Accent,r.Left,r.Top+7,2,r.Height-14);
            }
            Art.Line(g,Art.Fade(Art.Paper,38),1,r.Left,r.Bottom,r.Right,r.Bottom);
            if(mapping)PadArt.Binding(g,(PadButton)i,r.X+78,y);
            else Art.Text(g,row!=null?row.Label:i==ButtonRow?"Controller bindings":"Keyboard & mouse bindings",r.X+13,r.Top,310,r.Height,18,Art.Paper,true);
            if(!mapping && row==null){
                bool original=i==ButtonRow?model.Map==Settings.DefaultMap:model.Desktop.Original;
                Art.Text(g,original?"Original":"Custom",r.Right-217,r.Top,180,r.Height,17,Art.Dim,true,true);
                Art.Glyph(g,"right",r.Right-20,y,Art.Dim);
                continue;
            }
            if(row!=null && row.Toggle){
                bool on=row.Value!=0;
                Art.Text(g,row.Text,r.Right-118,r.Top,60,r.Height,16,on?Art.Paper:Art.Dim,true,true);
                using(var track=new SolidBrush(on?Art.RGB(0xd83a2b):Art.RGB(0x46474c)))
                using(var knob=new SolidBrush(Art.Paper)){
                    g.FillRectangle(track,r.Right-50,y-11,22,22);
                    g.FillEllipse(track,r.Right-61,y-11,22,22);
                    g.FillEllipse(track,r.Right-39,y-11,22,22);
                    g.FillEllipse(knob,r.Right-(on?36:58),y-8,16,16);
                }
                continue;
            }
            int left=r.Right-(mapping?177:272),right=r.Right-20;
            if(row!=null && row.Key=="OutputDevice")left=664;
            if(row!=null && row.Slider){
                left=SliderX-26;
                float x=SliderX+SliderLength*(row.Value-row.Min)/(float)(row.Max-row.Min);
                Art.Fill(g,Art.RGB(0x55565b),SliderX,y-2,SliderLength,4);
                Art.Fill(g,Art.Accent,SliderX,y-2,x-SliderX,4);
                using(var knob=new SolidBrush(Art.Paper)) g.FillEllipse(knob,x-6,y-6,12,12);
                Art.Text(g,row.Text,921,r.Y,102,r.Height,16,Art.Paper,true,true);
            }else if(mapping){
                PadArt.Binding(g,(PadButton)Settings.DefaultMap.IndexOf(model.Map[i]),(left+right)/2,y);
            }else{
                Art.Text(g,row.Text,left+13,r.Top,right-left-26,r.Height,17,Art.Paper,true,true);
                if(row.Choices.Length<2)continue;
            }
            Color arrow=highlight?Art.RGB(0xff624d):Art.Dim;
            Art.Glyph(g,"left",left,y,arrow);
            Art.Glyph(g,"right",right,y,arrow);
        }
        int focus=hot>=0&&!keyboard?hot:selected;
        Setting current=Row(focus);
        string hint=mapping?"Use left or right to swap buttons. The launcher always uses the original layout.":
            page==Settings.Controls && focus==ButtonRow?"Remap the 16 game buttons. The launcher always uses the standard layout.":
            page==Settings.Controls && focus==ButtonRow+1?"Bind gameplay actions to keys, mouse buttons or the wheel. Menu shortcuts stay the same.":
            current!=null?current.Hint:"Reset applies only to this page. Save changes to use these settings in the game.";
        string message=Error;
        if(message=="" && audioError && page==Settings.Audio)message="Music unavailable. Check your audio device or select a different track.";
        Art.Text(g,message!=""?message:hint,X,540,710,48,15,message!=""?Art.RGB(0xff9a83):Art.Dim);
        ActionButton(g,Reset,mapping?"Reset bindings":"Reset "+Settings.Categories[page].ToLowerInvariant(),false);
        if(!mapping)ActionButton(g,Cancel,"Cancel",false);
        ActionButton(g,Save,mapping?"Done":"Save changes",true);
        if(padActive){
            PadArt.Hint(g,307,646,PadButton.LB,"");PadArt.Hint(g,347,646,PadButton.RB,mapping?"Column":"Section");
            PadArt.Hint(g,462,646,PadButton.B,mapping?"Back":"Cancel");
            PadArt.Hint(g,558,646,PadButton.Start,mapping?"Done":"Save");
        }else Art.Text(g,mapping?"Esc    Back":"Tab    Switch section      Esc    Cancel",326,623,355,45,14,Art.Dim);
    }

    internal void ClearPointer(){pressed=hot=None;sliding=false;if(desktop!=null)desktop.ClearPointer();}
    void Show(int category){
        page=category;mapping=false;selected=0;ClearPointer();Error="";
    }
    void Back(){
        if(mapping){Show(Settings.Controls);selected=ButtonRow;}
        else close(false);
    }
    void Change(int id,int delta){
        Error="";
        if(id>=Nav && id<Nav+Settings.Categories.Length){Show(id-Nav);return;}
        if(id==Save){if(mapping)Back();else close(true);return;}
        if(id==Cancel){Back();return;}
        if(id==Reset){
            if(mapping)model.Map=Settings.DefaultMap;
            else model.Defaults(page);
            preview();return;
        }
        if(id<0 || id>=Count)return;
        if(mapping)model.Remap(id,delta);
        else if(page==Settings.Controls && id==ButtonRow){mapping=true;selected=0;ClearPointer();}
        else if(page==Settings.Controls && id==ButtonRow+1){
            ClearPointer();
            desktop=new DesktopEditor(model.Desktop,delegate {
                desktop=null;Show(Settings.Controls);selected=ButtonRow+1;keyboard=true;
            });
        }
        else {
            var row=Rows[id];
            model.Step(row,delta);
            if(row.Launcher)preview();
        }
    }
    void Slide(Setting row,int x){
        row.Value=row.Min+(int)Math.Round((row.Max-row.Min)*Math.Min(1,Math.Max(0,(x-SliderX)/(double)SliderLength)));
        if(row.Launcher)preview();
    }
    bool sliding;
    internal bool Move(Point p){
        if(desktop!=null)return desktop.Move(p);
        hot=At(p);
        if(sliding && pressed>=0){Slide(Row(pressed),p.X);return true;}
        keyboard=false;
        return hot!=None;
    }
    internal void Down(Point p){
        if(desktop!=null){desktop.Down(p);return;}
        pressed=hot=At(p);keyboard=false;
        if(pressed>=0)selected=pressed;
        var row=Row(pressed);
        sliding=row!=null && row.Slider && p.X>=SliderX-10 && p.X<=SliderX+SliderLength+10;
        if(sliding)Slide(row,p.X);
    }
    internal void Up(Point p){
        if(desktop!=null){desktop.Up(p);return;}
        int id=pressed;pressed=None;
        bool dragged=sliding;sliding=false;
        if(dragged || id==None || At(p)!=id)return;
        var box=Box(id);var row=Row(id);
        int mid=box.Right-(mapping?99:146);
        int dir=p.X>=box.Right-(mapping?213:320) && p.X<mid?-1:1;
        if(row!=null && row.Slider)dir=p.X<SliderX?-1:1;
        Change(id,dir);
    }
    internal void Key(Keys key){
        if(desktop!=null){desktop.Key(key);return;}
        if(sliding)return;
        keyboard=true;hot=None;
        switch(key){
            case Keys.Escape:Back();break;
            case Keys.Control|Keys.Enter:Change(Save,1);break;
            case Keys.Tab:case Keys.Control|Keys.Tab:case Keys.PageDown:
            case Keys.Shift|Keys.Tab:case Keys.PageUp:
                if(mapping){selected=selected<0?0:(selected+8)%16;break;}
                int n=Settings.Categories.Length;
                Show((page+(key==(Keys.Shift|Keys.Tab)||key==Keys.PageUp?-1:1)+n)%n);break;
            case Keys.Down:case Keys.Up:
                int buttons=mapping?2:3;
                int index=selected<0?Count+(selected==Save?buttons-1:-1-selected):selected;
                index=(index+(key==Keys.Up?-1:1)+Count+buttons)%(Count+buttons);
                selected=index<Count?index:index==Count+buttons-1?Save:Count-index-1;
                break;
            case Keys.Left:case Keys.Right:
                int d=key==Keys.Right?1:-1;
                if(selected<0){
                    if(mapping)selected=selected==Save?Reset:Save;
                    else selected=-(1+(-selected-1+d+3)%3);
                }else Change(selected,d);
                break;
            case Keys.M:model.Music.Step(1);preview();break;
            case Keys.Enter:case Keys.Space:Change(selected,1);break;
        }
    }
}
}

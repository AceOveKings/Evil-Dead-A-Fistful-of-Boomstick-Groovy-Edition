using System;
using System.Drawing;
using System.Windows.Forms;

namespace EvilDead {
internal sealed class DesktopEditor {
    const int Rows=DesktopBindings.GroupSize, Cols=DesktopBindings.Columns, Size=Rows*Cols;
    internal const int Reset=-1, Done=-3;
    const int None=-100, First=-11, Second=-12, Left=350, Right=1062, KeysX=610, Step=151;
    readonly DesktopBindings bindings;
    readonly Action finish;
    int group,selected,hot=None,pressed=None;
    bool keyboard=true;
    string notice="";
    internal bool Listening {get;private set;}
    internal DesktopEditor(DesktopBindings map,Action done){bindings=map;finish=done;}
    int Index(int cell){return group*Size+cell;}
    static Rectangle Box(int id){
        if(id==First || id==Second)return new Rectangle(Left+(id==First?0:360),147,352,33);
        return new Rectangle(KeysX+(id%Cols)*Step,211+(id/Cols)*26,Step-6,25);
    }
    int At(Point p){
        if(Options.ActionBox(Reset).Contains(p))return Reset;
        if(Options.ActionBox(Done).Contains(p))return Done;
        if(Box(First).Contains(p))return First;
        if(Box(Second).Contains(p))return Second;
        if(p.X>=Left && p.X<KeysX && p.Y>=211 && p.Y<211+Rows*26)return (p.Y-211)/26*Cols;
        for(int i=0;i<Size;i++)if(Box(i).Contains(p))return i;
        return None;
    }
    internal bool Active(int id){return id==(keyboard||Listening?selected:hot);}
    internal void Draw(Graphics g){
        int focus=keyboard||Listening?selected:hot;
        for(int n=0;n<2;n++){
            int id=n==0?First:Second;
            var r=Box(id);
            if(group==n || Active(id))Art.Fill(g,Art.Fade(Art.Accent,group==n?45:24),r.X,r.Y,r.Width,r.Height);
            Art.Text(g,n==0?"Movement & combat":"Weapons & spells",r.X,r.Y,r.Width,r.Height,16,
                group==n?Art.Paper:Art.Dim,true,true);
            Art.Line(g,group==n?Art.Accent:Art.Fade(Art.Paper,50),2,r.X,r.Bottom,r.Right,r.Bottom);
        }
        Art.Text(g,"Action",Left+10,182,220,28,14,Art.Dim,true);
        for(int col=0;col<Cols;col++)
            Art.Text(g,col==0?"Primary":col==1?"Alternate":"Extra",Box(col).X,182,Step-6,28,14,Art.Dim,true,true);
        for(int row=0;row<Rows;row++){
            int first=row*Cols,y=Box(first).Y;
            bool highlight=focus>=0 && focus/Cols==row;
            if(highlight){
                Art.Gradient(g,new Rectangle(Left,y,Right-Left,25),Art.Fade(Art.Paper,25),Art.Fade(Art.Paper,5),false);
                Art.Fill(g,Art.Accent,Left,y+1,2,23);
            }
            Art.Text(g,DesktopBindings.Labels[group*Rows+row],Left+10,y,248,25,16,Art.Paper,highlight);
            Art.Line(g,Art.Fade(Art.Paper,32),1,Left,y+25,Right,y+25);
            for(int col=0;col<Cols;col++){
                int id=first+col, key=bindings[Index(id)];
                var r=Box(id);
                bool active=Active(id),capture=active&&Listening;
                Color c=active?Art.Paper:key==0?Art.Fade(Art.Paper,85):Art.Dim;
                string label=capture?"Press input…":DesktopBindings.Name(key);
                int width=active?136:Math.Max(38,label.Length*9+22);
                if(active || key!=0){
                    int x=r.X+(r.Width-width)/2;
                    Art.Fill(g,active?Art.RGB(0x942518):Art.RGB(0x181919),x,y+2,width,21);
                    using(var line=new Pen(active?Art.RGB(0xff755d):Art.RGB(0x85734f)))
                        g.DrawRectangle(line,x,y+2,width,21);
                }
                Art.Text(g,label,r.X,y,r.Width,25,14,c,true,true);
            }
        }
        string hint=Listening?"Press a key, mouse button or scroll. Esc cancels. Delete clears an alternate input.":
                    "Click a slot or press Enter to bind. Reusing a key swaps the two assignments.";
        Art.Text(g,notice==""?hint:notice,Left,551,Right-Left,38,15,
            notice==""?Art.Dim:Art.RGB(0xf3b977));
    }
    internal void ClearPointer(){pressed=hot=None;}
    internal bool Move(Point p){if(!Listening){keyboard=false;hot=At(p);}return hot!=None || Listening;}
    internal void Down(Point p){keyboard=false;pressed=hot=At(p);}
    internal void Up(Point p){
        int id=pressed;pressed=None;
        if(id!=None && id==At(p))Activate(id);
    }
    void Activate(int id){
        notice="";
        if(id==Reset){bindings.Reset();return;}
        if(id==Done){finish();return;}
        if(id==First || id==Second){group=id==First?0:1;selected=0;return;}
        selected=id;Listening=true;keyboard=true;ClearPointer();
    }
    internal void CancelCapture(){Listening=false;notice="";ClearPointer();}
    internal void CaptureKey(int key){
        if(!Listening)return;
        if(key==(int)Keys.Escape){CancelCapture();return;}
        if(bindings.Assign(Index(selected),key==(int)Keys.Delete?0:key,out notice))Listening=false;
    }
    internal void Key(Keys key){
        if(Listening){if(key==Keys.Escape)CancelCapture();return;}
        keyboard=true;notice="";ClearPointer();
        switch(key){
            case Keys.Escape:case Keys.Control|Keys.Enter:finish();break;
            case Keys.PageUp:case Keys.PageDown:case Keys.Tab:case Keys.Shift|Keys.Tab:
                group=1-group;selected=0;break;
            case Keys.Up:case Keys.Down:
                if(selected<0)selected=key==Keys.Up?Size-Cols:0;
                else if(key==Keys.Up)selected=selected<Cols?Done:selected-Cols;
                else selected=selected>=Size-Cols?Done:selected+Cols;
                break;
            case Keys.Left:case Keys.Right:
                if(selected<0)selected=selected==Done?Reset:Done;
                else selected=selected/Cols*Cols+(selected%Cols+(key==Keys.Left?Cols-1:1))%Cols;
                break;
            case Keys.Enter:case Keys.Space:Activate(selected);break;
            case Keys.Delete:if(selected>=0)bindings.Assign(Index(selected),0,out notice);break;
        }
    }
}
}

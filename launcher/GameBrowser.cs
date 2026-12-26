using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace EvilDead {
// Native file dialogs remain available to mouse and keyboard users. With a
// controller we stay in the launcher, including when choosing a different disc.
internal sealed class GameBrowser {
    const int Visible=8, Top=206, Row=43, Up=-2, Exit=-3;
    readonly Action<string> finish;
    readonly bool folderOnly;
    sealed class Entry {
        internal string Name,Path,Kind;
        internal bool Select;
        internal Entry(string name,string path,string kind,bool select=false){
            Name=name;Path=path;Kind=kind;Select=select;
        }
    }
    List<Entry> entries;
    readonly Stack<KeyValuePair<string,int>> trail=new Stack<KeyValuePair<string,int>>();
    int position,first,press=-1,hover=-1;
    string location="",problem="";
    internal GameBrowser(bool folder,Action<string> done){
        folderOnly=folder;finish=done;Open("",0);
    }
    internal string Selected {get{return entries.Count==0?null:entries[position].Path;}}
    static void Shortcut(List<Entry> items,string name,string path){
        if(Directory.Exists(path))items.Add(new Entry(name,path,"Shortcut"));
    }
    bool Open(string path,int choice){
        var items=new List<Entry>();
        try{
            if(path.Length==0){
                foreach(string drive in Environment.GetLogicalDrives())
                    items.Add(new Entry("Drive "+drive,drive,"Drive"));
                Shortcut(items,"Downloads",Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),"Downloads"));
                Shortcut(items,"Desktop",Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory));
                Shortcut(items,"Documents",Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
            }else{
                if(folderOnly && (File.Exists(Path.Combine(path,"Default.xbe")) || File.Exists(Path.Combine(path,@"game\Default.xbe"))))
                    items.Add(new Entry("Use this folder",path,"Import",true));
                var folders=new List<Entry>();var files=new List<Entry>();
                foreach(var f in new DirectoryInfo(path).EnumerateFileSystemInfos()){
                    if((f.Attributes&(FileAttributes.Hidden|FileAttributes.System))!=0)continue;
                    if(f is DirectoryInfo)folders.Add(new Entry(f.Name,f.FullName,"Folder"));
                    else if(!folderOnly && (f.Extension.Equals(".iso",StringComparison.OrdinalIgnoreCase) ||
                                             f.Extension.Equals(".xiso",StringComparison.OrdinalIgnoreCase)))
                        files.Add(new Entry(f.Name,f.FullName,"Xbox image",true));
                }
                Comparison<Entry> byName=(a,b)=>StringComparer.OrdinalIgnoreCase.Compare(a.Name,b.Name);
                files.Sort(byName);folders.Sort(byName);
                items.AddRange(files);items.AddRange(folders);
            }
        }catch(UnauthorizedAccessException){problem="Windows denied access to this folder.";return false;}
        catch(IOException){problem="This drive or folder is unavailable.";return false;}
        entries=items;location=path;problem="";first=0;
        MoveTo(Math.Min(choice,entries.Count-1));
        return true;
    }
    void MoveTo(int index){
        if(entries.Count==0){position=first=0;return;}
        position=Math.Max(0,Math.Min(entries.Count-1,index));
        if(position<first)first=position;
        if(position>=first+Visible)first=position-Visible+1;
    }
    void GoBack(){
        if(trail.Count==0){finish(null);return;}
        var old=trail.Pop();
        if(!Open(old.Key,old.Value)){trail.Clear();Open("",0);}
    }
    void Select(){
        if(entries.Count==0)return;
        Entry item=entries[position];
        if(item.Select){finish(item.Path);return;}
        var old=new KeyValuePair<string,int>(location,position);
        if(Open(item.Path,0))trail.Push(old);
    }
    internal void Key(Keys key){
        hover=-1;problem="";
        switch(key){
            case Keys.Escape:case Keys.Back:GoBack();break;
            case Keys.Y:finish(null);break;
            case Keys.Enter:case Keys.Space:Select();break;
            case Keys.Up:MoveTo(position-1);break;
            case Keys.Down:MoveTo(position+1);break;
            case Keys.Left:case Keys.PageUp:MoveTo(position-Visible);break;
            case Keys.Right:case Keys.PageDown:MoveTo(position+Visible);break;
            case Keys.Home:MoveTo(0);break;
            case Keys.End:MoveTo(entries.Count-1);break;
        }
    }
    static readonly Rectangle Parent=new Rectangle(167,586,134,44),Cancel=new Rectangle(818,586,134,44);
    int At(Point p){
        if(Parent.Contains(p))return Up;
        if(Cancel.Contains(p))return Exit;
        if(p.X<169 || p.X>950 || p.Y<Top || p.Y>=Top+Row*Visible)return -1;
        int index=first+(p.Y-Top)/Row;
        return index<entries.Count?index:-1;
    }
    internal bool Move(Point p){
        hover=At(p);
        if(hover>=0)position=hover;
        return hover!=-1;
    }
    internal void Down(Point p){press=At(p);}
    internal void Release(Point p){
        int id=press;press=-1;
        if(At(p)!=id)return;
        if(id==Exit)finish(null);
        else if(id==Up)GoBack();
        else if(id>=0){position=id;Select();}
    }
    internal void Draw(Graphics g){
        using(var shade=new SolidBrush(Color.FromArgb(191,Color.Black)))g.FillRectangle(shade,g.VisibleClipBounds);
        Art.Fill(g,Art.RGB(0x111216),139,80,842,573);
        Art.Line(g,Art.Accent,3,139,80,981,80);
        Art.Text(g,folderOnly?"Select Xbox game folder":"Select Xbox disc image",166,94,630,50,27,Art.Paper,true);
        if(entries.Count>0)Art.Text(g,(position+1)+" / "+entries.Count,810,97,143,45,16,Art.Dim,true,true);
        string path=location.Length==0?"This PC":location;
        if(path.Length>80)path=path.Substring(0,3)+"…"+path.Substring(path.Length-70);
        Art.Text(g,path,167,141,784,32,17,Art.Paper,true);
        string tip=folderOnly?"Open the folder with Default.xbe, then select Use this folder.":"Choose your original Xbox ISO or XISO for A Fistful of Boomstick.";
        Art.Text(g,problem.Length>0?problem:tip,167,170,784,26,15,problem.Length>0?Art.RGB(0xff9d87):Art.Dim);
        if(entries.Count==0)Art.Text(g,"No matching files or folders here. Go back to choose another location.",165,292,790,78,18,Art.Dim,false,true);
        for(int i=first;i<Math.Min(first+Visible,entries.Count);i++){
            int y=Top+Row*(i-first);
            var item=entries[i];bool active=i==position;
            if(active){
                Art.Gradient(g,new Rectangle(168,y,782,Row),Art.Fade(Art.Accent,79),Art.Fade(Art.Accent,16),false);
                Art.Fill(g,Art.Accent,168,y,3,Row);
            }
            Art.Glyph(g,item.Select?"iso":"folder",195,y+21,active?Art.Paper:Art.Dim);
            Art.Text(g,item.Name,218,y,570,Row,17,Art.Paper,active);
            Art.Text(g,item.Kind,792,y,130,Row,14,item.Select?Art.RGB(0xf1c383):Art.Dim,true,true);
            if(active)Art.Glyph(g,"right",928,y+21,Art.Paper);
            Art.Line(g,Art.Fade(Art.Paper,32),1,168,y+Row,950,y+Row);
        }
        Art.Action(g,Parent,"Back","back",false,hover==Up,false);
        Art.Action(g,Cancel,"Cancel","",false,hover==Exit,false);
        PadArt.Hint(g,333,609,PadButton.A,"Select");PadArt.Hint(g,434,609,PadButton.B,"Back");
        PadArt.Hint(g,527,609,PadButton.LB,"");PadArt.Hint(g,568,609,PadButton.RB,"Page");
        PadArt.Hint(g,684,609,PadButton.Y,"Cancel");
    }
}
}

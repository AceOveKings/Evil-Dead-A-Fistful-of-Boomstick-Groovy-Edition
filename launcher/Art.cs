using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Reflection;
using System.IO;
using System.Windows.Forms;

namespace EvilDead {
// The controls are laid out on the original 1120 by 702 design. Extend the
// canvas around it and keep a single uniform scale for both rendering and input.
internal struct Viewport {
    internal readonly Size Pixels;
    internal readonly float Scale;
    internal readonly Rectangle Frame;
    internal Viewport(Size pixels){
        Pixels=pixels;
        Scale=Math.Min((float)pixels.Width/Art.W,(float)pixels.Height/Art.H);
        int w=(int)Math.Round(pixels.Width/Scale),h=(int)Math.Round(pixels.Height/Scale);
        Frame=new Rectangle((Art.W-w)/2,(Art.H-h)/2,w,h);
    }
    internal void Apply(Graphics g){
        g.ScaleTransform(Scale,Scale);
        g.TranslateTransform(-Frame.X,-Frame.Y);
    }
    internal Point Local(Point p){
        return new Point(Frame.X+(int)Math.Floor(p.X/Scale),Frame.Y+(int)Math.Floor(p.Y/Scale));
    }
}

internal static class Art {
    public const int W=1120, H=702, HeaderHeight=82;
    public static readonly Color Paper=RGB(0xf2e9d5), Dim=RGB(0xb5b3ae), Accent=RGB(0xea4232);
    internal static Color RGB(int c) {return Color.FromArgb(255,(c>>16)&255,(c>>8)&255,c&255);}
    internal static Color Fade(Color c,int a) {return Color.FromArgb(a,c);}
    internal static void Quality(Graphics g){
        g.SmoothingMode=SmoothingMode.AntiAlias;
        g.InterpolationMode=InterpolationMode.HighQualityBicubic;
        g.PixelOffsetMode=PixelOffsetMode.HighQuality;
        g.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;
    }
    internal static void Fill(Graphics g,Color c,float x,float y,float w,float h){
        using (var b=new SolidBrush(c)) g.FillRectangle(b,x,y,w,h);
    }
    internal static void Line(Graphics g,Color c,float weight,float x,float y,float X,float Y) {
        using(var pen=new Pen(c,weight))g.DrawLine(pen,x,y,X,Y);
    }
    public static void Gradient(Graphics g,RectangleF box,Color from,Color to,bool vertical) {
        using (var brush=new LinearGradientBrush(box,from,to,vertical?90f:0f)){
            brush.WrapMode=WrapMode.TileFlipXY;
            g.FillRectangle(brush,box);
        }
    }
    public static void Text(Graphics g,string s, float x,float y,float width,float height,
                float size, Color c, bool heavy=false, bool center=false, string family=null) {
        using(var f=new Font(family??(heavy?"Segoe UI Semibold":"Segoe UI"),size,FontStyle.Regular,GraphicsUnit.Pixel))
        using(var b=new SolidBrush(c))
        using(var sf=new StringFormat()){
            sf.Alignment=center?StringAlignment.Center:StringAlignment.Near;
            sf.LineAlignment=StringAlignment.Center;
            sf.Trimming=StringTrimming.EllipsisCharacter;
            sf.FormatFlags=StringFormatFlags.LineLimit;
            g.DrawString(s,f,b,new RectangleF(x,y,width,height),sf);
        }
    }
    // Fit the visible outlines, independent of the font's baseline metrics.
    static void Type(Graphics g,string s,string family,FontStyle style,RectangleF rect,
               Color top, Color bottom,Color outline, float weight) {
        using(var font=new FontFamily(family))
        using(var path=new GraphicsPath())
        using(var matrix=new Matrix())
        using(var brush=new LinearGradientBrush(rect,top,bottom,90f)) {
            path.AddString(s,font,(int)style,128f,new PointF(0,0),StringFormat.GenericTypographic);
            RectangleF b=path.GetBounds();
            matrix.Translate(rect.X,rect.Y);matrix.Scale(rect.Width/b.Width,rect.Height/b.Height);matrix.Translate(-b.X,-b.Y);
            path.Transform(matrix);
            if(weight>0)using(var p=new Pen(outline,weight)){p.LineJoin=LineJoin.Round;g.DrawPath(p,path);}
            g.FillPath(brush,path);
        }
    }
    static void Caps(Graphics g,string text, float x,float y, float width, float height, Color c) {
        Type(g,text,"Segoe UI",FontStyle.Bold,new RectangleF(x,y,width,height),c,c,c,0);
    }
    static Bitmap Asset(string name) {
        using (Stream stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name+".png"))
        using (var image=new Bitmap(stream))return new Bitmap(image);
    }
    static void Ink(Graphics g,int seed,Rectangle box,int count, bool highlights) {
        var rand=new Random(seed);
        using (var ink=new SolidBrush(Color.Black)){
            for(int i=0;i<count;i++){
                float x=box.X+rand.Next(box.Width),y=box.Y+rand.Next(box.Height);
                float d=(float)Math.Pow(rand.NextDouble(),6);
                ink.Color=Color.FromArgb(rand.Next(20,155), highlights&&rand.Next(6)==0?Paper:RGB(0x100c0b));
                g.FillRectangle(ink,x,y,.55f+d*1.7f,.55f+d*1.2f);
                if(i%83==0)g.FillPolygon(ink,new PointF[]{new PointF(x,y),new PointF(x+.9f,y-1.7f),new PointF(x+rand.Next(2,10),y-rand.Next(1,8))});
            }
        }
    }
    static void Wordmark(Graphics g,bool regen) {
        using (var logo=new Bitmap(930,420,PixelFormat.Format32bppPArgb)){
            using (var l=Graphics.FromImage(logo)){
                Quality(l);
                l.ScaleTransform(2,2);
                Type(l,"EVIL DEAD","Impact",FontStyle.Regular,new RectangleF(8,6,441,103),
                    regen?RGB(0xffe6a4):RGB(0xff4c36),regen?RGB(0xb88a49):RGB(0xb21414),RGB(0x240a06),1.9f);
                Color cream=RGB(0xffefd3), shade=RGB(0xc8baa0);
                if(regen){
                    Type(l,"REGENERATION","Georgia",FontStyle.Bold,new RectangleF(10,125,435,39),
                        RGB(0xffefc8),RGB(0xca914f),RGB(0x201107),1.2f);
                } else {
                    Type(l,"A   F I S T F U L   O F","Georgia",FontStyle.Bold,new RectangleF(100,121,255,21),cream,shade,Color.Black,1);
                    Line(l,shade,1,11,131,82,131);Line(l,shade,1,372,131,445,131);
                    Type(l,"BOOMSTICK","Georgia",FontStyle.Bold,new RectangleF(7,153,442,49),cream,shade,Color.Black,1.5f);
                }
                var previous=l.CompositingMode;
                l.CompositingMode=CompositingMode.SourceCopy;
                var random=new Random(130);
                using (var brush=new SolidBrush(Color.Transparent)){
                    for(int i=0;i<4130;i++){
                        float x=random.Next(456),y=random.Next(206);
                        float d=(float)Math.Pow(random.NextDouble(),5);
                        l.FillRectangle(brush,x,y,.4f+1.45f*d,.5f+.8f*d);
                        if(i%64==0)l.FillPolygon(brush,new PointF[]{new PointF(x,y),new PointF(x+.8f,y+1),new PointF(x+random.Next(2,11),y-random.Next(1,8))});
                    }
                }
                l.CompositingMode=previous;
            }
            g.DrawImage(logo,52,regen?225:169,465,210);
        }
    }
    static void Stamp(Graphics g){
        var s=g.Save();
        g.TranslateTransform(68,469);g.RotateTransform(-5);
        Color red=RGB(0xfb4936);
        using (var pen=new Pen(red,3)){
            g.DrawRectangle(pen,0,0,312,72);pen.Width=1;g.DrawRectangle(pen,5,5,302,62);
        }
        Type(g,"COMING SOON","Impact",FontStyle.Regular,new RectangleF(17,14,277,43),red,RGB(0xd5241b),red,0);
        Ink(g,112,new Rectangle(0,0,312,73),1750,false);
        g.Restore(s);
    }
    // Cache the current page at the window's pixel resolution. Keep the art's
    // aspect ratio and fade its edges on very wide or tall displays.
    public static Bitmap Background(Viewport view,bool regen,bool options){
        var b=new Bitmap(view.Pixels.Width,view.Pixels.Height,PixelFormat.Format32bppPArgb);
        using(var g=Graphics.FromImage(b)){
            Quality(g);
            view.Apply(g);
            var frame=view.Frame;
            var area=new Rectangle(frame.X,frame.Y+HeaderHeight,frame.Width,frame.Height-HeaderHeight);
            if(options)OptionsBackdrop(g,area);
            else GameBackdrop(g,area,regen);
            g.TranslateTransform(frame.X,frame.Y);
            Fill(g,RGB(0x0c0d10),0,0,frame.Width,HeaderHeight);
            Line(g,RGB(0x333135),1,0,81,frame.Width,81);
            using(var icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath))
                g.DrawIcon(icon,new Rectangle(25,17,46,46));
            Type(g,"EVIL DEAD","Georgia",FontStyle.Bold,new RectangleF(80,23,123,18),Paper,Paper,Paper,0);
            Caps(g,"L A U N C H E R",81,49,112,10,RGB(0xcbbaaa));
            if(options){
                Line(g,Fade(Paper,45),1,249,28,249,53);
                Text(g,"A Fistful of Boomstick",275,1,400,78,17,Dim,true);
            }else{
                Tab(g,0,regen,"boomstick-cover","A Fistful of Boomstick");
                Tab(g,1,regen,"regeneration-cover","Regeneration");
            }
            Line(g,Fade(Color.White,42),1,frame.Width-157,28,frame.Width-157,53);
            using(var outline=new Pen(Fade(Color.White,44)))g.DrawRectangle(outline,0,0,frame.Width-1,frame.Height-1);
        }
        return b;
    }
    static void Edition(Graphics g){
        Color brass=RGB(0xd5a15d);
        Type(g,"G R O O V Y    E D I T I O N","Georgia",FontStyle.Bold,
             new RectangleF(146,392,268,18),RGB(0xffe19b),brass,RGB(0x1a0f07),1.2f);
        using(var b=new SolidBrush(brass))
        foreach(int sign in new[]{-1,1}){
            float x=280+sign*151;
            Line(g,brass,1.25f,x,401,280+sign*218,401);
            g.FillPolygon(b,new[]{new PointF(x,397),new PointF(x+4,401),new PointF(x,405),new PointF(x-4,401)});
        }
    }
    // Use one coordinate system for both original crops. The 1038x576
    // picture supplies the hair and window. The 1400x700 picture starts 72
    // pixels lower and supplies the face, shotgun and unobstructed shirt.
    static void BoomstickArt(Graphics g,float x,float y,float width){
        var saved=g.Save();
        g.TranslateTransform(x,y);
        g.ScaleTransform(width/1400f,width/1400f);
        using(var wide=Asset("boomstick-wide"))
            g.DrawImage(wide,6f,0f,1394f,774f);
        // Skip the upper-left title. All other areas below this join come
        // from the larger crop, including the clear lower-right corner.
        var clip=g.Save();
        using(var detail=Asset("boomstick")){
            g.ExcludeClip(new Rectangle(16,68,606,184));
            g.DrawImage(detail,0f,72f,1400f,700f);
        }
        g.Restore(clip);
        // Fade the straight top edge on either side of Ash's hair.
        using(var path=new GraphicsPath()){
            path.AddPolygon(new[]{new Point(750,0),new Point(750,64),new Point(739,78),
                new Point(737,132),new Point(941,132),new Point(933,64),new Point(933,0)});
            using(var crown=new Region(path))g.ExcludeClip(crown);
        }
        Fill(g,Color.Black,0,0,1400,67);
        Gradient(g,new RectangleF(0,65,1400,55),Color.Black,Fade(Color.Black,0),true);
        g.Restore(saved);
    }
    static void BoomstickBackdrop(Graphics g,Rectangle area){
        var night=RGB(0x08090c);
        g.Clear(night);
        float extra=Math.Min(180,area.Right-W);
        float width=1024+Math.Min(56,extra*.45f);
        var art=new RectangleF(W+extra-width,87,width,width*772/1400f);
        BoomstickArt(g,art.Left,art.Top,art.Width);
        Fill(g,night,area.Left,area.Top,321-area.Left,area.Height);
        Gradient(g,new RectangleF(320,area.Top,319,area.Height),night,Fade(night,0),false);
        Gradient(g,new RectangleF(0,area.Top,673,area.Height),Fade(night,208),Fade(night,0),false);
        Gradient(g,new RectangleF(art.Left,art.Top-1,art.Width,60),night,Fade(night,0),true);
        if(area.Right>art.Right)
            Gradient(g,new RectangleF(art.Right-89,art.Top,90,art.Height),Fade(night,0),night,false);
        else
            Gradient(g,new RectangleF(art.Right-120,art.Top,120,art.Height),Fade(night,0),Fade(night,33),false);
        Gradient(g,new RectangleF(area.Left,art.Bottom-101,area.Width,101),Fade(night,0),night,true);
        Fill(g,night,area.Left,art.Bottom-1,area.Width,area.Bottom-art.Bottom+1);
    }
    static void RegenerationBackdrop(Graphics g,Rectangle area){
        Color night=RGB(0x080e0b);
        g.Clear(night);
        int top=area.Top, height=area.Height;
        int extra=Math.Min(180,area.Right-W);
        using(var picture=Asset("regeneration")){
            g.DrawImage(picture,251+extra,-461,968,1452);
        }
        int fadeStart=251+extra;
        Fill(g,night,area.X,top,fadeStart-area.X+1,height);
        Gradient(g,new RectangleF(fadeStart,top,342,height),night,Fade(night,0),false);
        Gradient(g,new RectangleF(0,top,714,height),Fade(night,197),Fade(night,0),false);
        Gradient(g,new RectangleF(867+extra,top,256,height),Fade(night,0),Fade(night,80),false);
        if(area.Right>W+extra){
            Fill(g,night,W+extra,top,area.Right-W-extra,height);
            Gradient(g,new RectangleF(W+extra-170,top,170,height),Fade(night,0),night,false);
        }
        if(top<42)Fill(g,night,area.Left,top,area.Width,42-top);
        Gradient(g,new RectangleF(area.Left,42,area.Width,180),night,Fade(night,0),true);
        Gradient(g,new RectangleF(area.Left,412,area.Width,291),Fade(night,0),night,true);
        Fill(g,night,area.Left,H,area.Width,area.Bottom-H);
    }
    static void GameBackdrop(Graphics g,Rectangle area,bool regen){
        if(regen)RegenerationBackdrop(g,area);else BoomstickBackdrop(g,area);
        Gradient(g,new RectangleF(area.X,630,area.Width,area.Bottom-630),Fade(Color.Black,0),Fade(Color.Black,210),true);
        Wordmark(g,regen);
        if(regen)Stamp(g);else Edition(g);
        int y=regen?191:135;
        Line(g,regen?RGB(0xc0a362):Accent,2,61,y+6,89,y+6);
        Caps(g,"O R I G I N A L   X B O X",102,y,129,11,Paper);
        Fill(g,Fade(Paper,135),245,y+4,3,3);
        Caps(g,regen?"2 0 0 5":"2 0 0 3",262,y,40,11,Paper);
        Line(g,Fade(Color.White,40),1,60,630,1060,630);
    }
    internal static void Version(Graphics g){
        Caps(g,"W I N D O W S   x 6 4",897,659,95,10,Dim);
        Fill(g,Fade(Paper,96),1007,657,1,14);
        Caps(g,"R C  3",1025,659,32,10,Dim);
    }
    public static Rectangle TabRect(int i){return i==0?new Rectangle(252,0,276,82):new Rectangle(528,0,212,82);}
    static void OptionsBackdrop(Graphics g,Rectangle area){
        var night=RGB(0x0b0c0f);
        g.Clear(night);
        BoomstickArt(g,156,64,1090);
        Fill(g,Fade(night,205),area.X,area.Y,area.Width,area.Height);
        Gradient(g,new RectangleF(155,area.Y,580,area.Height),night,Fade(night,0),false);
        Gradient(g,new RectangleF(1080,area.Y,166,area.Height),Fade(night,0),night,false);
        Gradient(g,new RectangleF(156,63,1090,98),night,Fade(night,0),true);
        Gradient(g,new RectangleF(area.X,278,area.Width,424),Fade(night,0),night,true);
        Fill(g,night,area.X,H,area.Width,area.Bottom-H);
        Type(g,"OPTIONS","Impact",FontStyle.Regular,new RectangleF(56,125,176,48),Paper,RGB(0xcabca4),Paper,0);
        Ink(g,52,new Rectangle(56,125,176,48),590,false);
        Line(g,Fade(Paper,50),1,311,124,311,559);
        Line(g,Fade(Paper,50),1,56,594,1063,594);
    }
    public static void OptionsButton(Graphics g,Rectangle r,bool hot){
        if(hot)Fill(g,Fade(Color.White,18),r.X,r.Y,r.Width,r.Height);
        Color c=hot?Paper:RGB(0xd9d5ce);
        Glyph(g,"settings",r.X+24,r.Y+23,c);
        Text(g,"Options",r.X+42,r.Y-1,77,r.Height,16,c,true);
    }
    static void Tab(Graphics g,int i,bool regen,string image,string text){
        Rectangle r=TabRect(i);
        bool active=(i==1)==regen;
        if(active){
            Gradient(g,r,Fade(Accent,0),Fade(Accent,37),true);
            Fill(g,Accent,r.X,79,r.Width,3);
        }
        using (var cover=Asset(image)) g.DrawImage(cover,r.X+23,15,34,51);
        if(!active)Fill(g,Fade(Color.Black,93),r.X+23,15,34,51);
        Text(g,text,r.X+70,3,r.Width-76,75,17,active?Paper:RGB(0xb9b9b8),true);
    }

    internal static void Glyph(Graphics g,string symbol, float cx,float cy,Color c){
        var state=g.Save();
        g.TranslateTransform(cx,cy);
        using(var p=new Pen(c,1.65f))
        using(var b=new SolidBrush(c)){
            p.LineJoin=LineJoin.Round;
            switch(symbol){
                case "settings":
                    for(int i=0;i<8;i++){
                        g.DrawLine(p,0,-7,0,-10);g.RotateTransform(45);
                    }
                    g.DrawEllipse(p,-7,-7,14,14);g.DrawEllipse(p,-2.5f,-2.5f,5,5);break;
                case "mute":case "music":
                    g.FillPolygon(b,new Point[]{new Point(-10,-3),new Point(-6,-3),new Point(-1,-8),
                        new Point(-1,8),new Point(-6,3),new Point(-10,3)});
                    if(symbol=="mute"){g.DrawLine(p,3,-3,10,4);g.DrawLine(p,3,4,10,-3);}
                    else{g.DrawArc(p,-4,-6,10,12,-51,102);g.DrawArc(p,-9,-10,19,20,-51,102);}
                    break;
                case "display":
                    g.DrawRectangle(p,-10,-8,20,13);g.DrawLine(p,0,5,0,9);g.DrawLine(p,-6,9,6,9);break;
                case "graphics":
                    g.DrawPolygon(p,new Point[]{new Point(0,-10),new Point(9,-5),new Point(9,5),new Point(0,10),new Point(-9,5),new Point(-9,-5)});
                    g.DrawLines(p,new Point[]{new Point(-9,-5),new Point(0,0),new Point(9,-5)});g.DrawLine(p,0,0,0,10);break;
                case "controls":
                    g.DrawBezier(p,-11,4,-9,-11,-6,-6,0,-6);
                    g.DrawBezier(p,0,-6,6,-6,9,-11,11,4);
                    g.DrawBezier(p,11,4,11,14,5,4,3,4);g.DrawLine(p,3,4,-3,4);
                    g.DrawBezier(p,-3,4,-5,4,-11,14,-11,4);
                    g.DrawLine(p,-7,-1,-3,-1);g.DrawLine(p,-5,-3,-5,1);
                    g.FillEllipse(b,3,-1,2.7f,2.7f);g.FillEllipse(b,6,-4,2.7f,2.7f);break;
                case "interface":
                    g.DrawRectangle(p,-10,-8,20,16);g.DrawLine(p,-10,-3,10,-3);g.DrawLine(p,-4,-3,-4,8);break;
                case "left":case "right":
                    int d=symbol=="left"?1:-1;
                    g.DrawLines(p,new Point[]{new Point(3*d,-6),new Point(-3*d,0),new Point(3*d,6)});break;
                case "iso":
                    g.DrawEllipse(p,-10,-10,20,20);
                    g.DrawEllipse(p,-2,-2,4,4);
                    g.DrawArc(p,-7,-7,14,14,190,63);
                    g.DrawArc(p,-7,-7,14,14,10,63);
                    break;
                case "folder":
                    g.DrawPolygon(p,new Point[]{new Point(-10,-7),new Point(-3,-7),new Point(0,-4),
                        new Point(10,-4),new Point(10,8),new Point(-10,8)});
                    g.DrawLine(p,-10,-2,9,-2); break;
                case "play":
                    g.FillPolygon(b,new Point[]{new Point(-6,-10),new Point(10,0),new Point(-6,10)});break;
                case "check":
                    g.DrawEllipse(p,-9,-9,18,18);
                    g.DrawLines(p,new Point[]{new Point(-4,0),new Point(-1,3),new Point(5,-4)});break;
                case "help":
                    g.DrawEllipse(p,-9,-9,18,18);
                    Text(g,"?",-12,-13,24,24,14,c,true,true);break;
                case "exit":
                    g.DrawLine(p,-6,-6,6,6);g.DrawLine(p,6,-6,-6,6);break;
                case "minus": g.DrawLine(p,-7,0,7,0);break;
                case "maximize":g.DrawRectangle(p,-6,-6,12,12);break;
                case "restore":
                    g.DrawLines(p,new Point[]{new Point(-3,-4),new Point(-3,-7),new Point(7,-7),new Point(7,3),new Point(4,3)});
                    g.DrawRectangle(p,-7,-3,10,10);break;
                case "back":
                    g.DrawLine(p,-8,0,8,0);g.DrawLines(p,new Point[]{new Point(-1,-7),new Point(-8,0),new Point(-1,7)});break;
            }
        }
        g.Restore(state);
    }
    public static void Action(Graphics g,Rectangle r,string text,string icon,bool primary,bool hot,bool focus){
        Color foreground=primary?Color.White:Paper;
        if(primary){
            Gradient(g,r,hot?RGB(0xff5643):RGB(0xe33829),hot?RGB(0xd52720):RGB(0xb01613),true);
            Ink(g,33,r,280,true);
        }else Fill(g,Fade(hot?RGB(0x37312f):RGB(0x111215),228),r.X,r.Y,r.Width,r.Height);
        using(var pen = new Pen(focus?Paper:primary?Fade(Paper,52):Fade(Paper,hot?230:115),focus?2:1))
            g.DrawRectangle(pen,r);
        float mid=r.X+r.Width/2,cy=r.Y+r.Height/2;
        float len;
        using(var f=new Font("Segoe UI Semibold",17,GraphicsUnit.Pixel))
            len=g.MeasureString(text,f).Width;
        if(icon!="")Glyph(g,icon,mid-len/2-9,cy,foreground);
        Text(g,text,r.Left+(icon==""?0:15),r.Top-1,r.Width,r.Height,17,foreground,true,true);
    }
    public static void Chrome(Graphics g, Rectangle box,string kind,bool hot){
        if (hot)Fill(g,kind=="exit"?RGB(0xa61f19):Fade(Color.White,15),box.X,box.Y,box.Width,box.Height);
        Glyph(g,kind,box.X+box.Width/2,box.Y+box.Height/2,hot?Color.White:Dim);
    }
    public static void Status(Graphics g,string text,bool ready){
        using (var b = new SolidBrush(ready?RGB(0x8bc09b):RGB(0xd3ac69)))g.FillEllipse(b,61,661,7,7);
        Text(g,text,79,645,750,37,14,Dim,true);
    }
    public static void Panel(Graphics g, bool drag){
        using(var shade=new SolidBrush(Fade(Color.Black,182)))g.FillRectangle(shade,g.VisibleClipBounds);
        Fill(g,RGB(0x131519),249,137,622,428);
        Line(g,Accent,3,249,138,871,138);
        if(drag){
            Glyph(g,"iso",560,300,Accent);
            Text(g,"Drop your Xbox ISO or game folder",275,322,570,50,23,Paper,true,true);
            return;
        }
        Text(g,"Setup help",290,161,535,49,29,Paper,true);
        Text(g,"Choose your copy of A Fistful of Boomstick",290,220,540,32,18,Paper,true);
        Text(g,"Select an original Xbox ISO or XISO, or choose the extracted folder containing Default.xbe. You can also drop either onto the launcher.",290,256,530,69,16,Dim);
        Text(g,"Everything stays on this PC",290,341,540,35,18,Paper,true);
        Text(g,"Allow 5 GB of free space in a writable folder. Setup runs offline and can take several minutes. Keep this folder together. You can play without the disc image after setup.",290,375,535,83,16,Dim);
    }
}
}

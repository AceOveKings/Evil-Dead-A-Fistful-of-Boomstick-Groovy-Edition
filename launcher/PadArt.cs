using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Text;

namespace EvilDead {
// Same order as ButtonMap, including the two stick clicks.
internal enum PadButton { A,B,X,Y,LB,RB,LT,RT,Up,Down,Left,Right,Start,Back,LS,RS }

internal static class PadArt {
    static readonly Bitmap[] faces=new Bitmap[4];
    static Bitmap stick;
    static readonly Bitmap[] symbols=new Bitmap[4];
    static bool ps,dualSense;
    internal static void Select(int mode,int kind){
        ps=mode==2 || (mode==0 && kind>=Controller.DualShock);
        dualSense=ps && kind==Controller.DualSense;
    }
    internal static string Label(PadButton key){
        if(ps){
            switch(key){
                case PadButton.A:return "Cross";
                case PadButton.B:return "Circle";
                case PadButton.X:return "Square";
                case PadButton.Y:return "Triangle";
                case PadButton.LB:return "L1";
                case PadButton.RB:return "R1";
                case PadButton.LT:return "L2";
                case PadButton.RT:return "R2";
                case PadButton.Start:return "Options";
                case PadButton.Back:return dualSense?"Create":"Share";
                case PadButton.LS:return "L3";
                case PadButton.RS:return "R3";
            }
        }
        return key>=PadButton.LS?key+" click":key.ToString();
    }
    static readonly Color ink=Color.FromArgb(24,23,19), bone=Color.FromArgb(226,223,201);
    static readonly Color[] colors={Art.RGB(0x98cd22),Art.RGB(0xf24731),Art.RGB(0x3f9ded),Art.RGB(0xffcc16)};

    // The launcher also runs without an import. Keep its built-in glyphs if
    // the user's title font is absent, truncated or in an unknown format.
    static int Offset(byte[] data,int at){
        uint value=BitConverter.ToUInt32(data,at);
        if(value>data.Length)throw new InvalidDataException();
        return (int)value;
    }
    static Color RGB565(int c){
        int r=c>>11,g=(c>>5)&63,b=c&31;
        return Color.FromArgb((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2));
    }
    // A face button is one 32x32 BC3 texture. Decode only the top mip.
    static Bitmap Face(byte[] data,int start){
        if(start+1024>data.Length)throw new InvalidDataException();
        var image=new Bitmap(32,32);
        var alpha=new int[8];
        var rgb=new Color[4];
        for(int i=0;i<64;i++){
            int p=start+i*16;
            alpha[0]=data[p];alpha[1]=data[p+1];
            int steps=alpha[0]>alpha[1]?7:5;
            alpha[6]=0;alpha[7]=255;
            for(int j=1;j<steps;j++)alpha[j+1]=((steps-j)*alpha[0]+j*alpha[1])/steps;
            ulong mask=BitConverter.ToUInt64(data,p)>>16;
            Color a=rgb[0]=RGB565(BitConverter.ToUInt16(data,p+8));
            Color b=rgb[1]=RGB565(BitConverter.ToUInt16(data,p+10));
            for(int j=1;j<=2;j++)
                rgb[j+1]=Color.FromArgb(((3-j)*a.R+j*b.R)/3,((3-j)*a.G+j*b.G)/3,((3-j)*a.B+j*b.B)/3);
            uint pixels=BitConverter.ToUInt32(data,p+12);
            for(int j=0;j<16;j++){
                image.SetPixel((i%8)*4+j%4,(i/8)*4+j/4,Color.FromArgb(alpha[mask&7],rgb[pixels&3]));
                mask>>=3;pixels>>=2;
            }
        }
        return image;
    }
    // The palette has no usable alpha. Match the cap and socket silhouette
    // that debug_menu_art.cpp applies to the game's swizzled stick image.
    static Bitmap Stick(byte[] data,int start,int palette){
        if(start+4096>data.Length || palette+1024>data.Length)throw new InvalidDataException();
        var image=new Bitmap(64,64);
        for(int y=0;y<64;y++)for(int x=0;x<64;x++){
            int index=0;
            for(int bit=0;bit<6;bit++)index|=((x&(1<<bit))<<bit)|((y&(1<<bit))<<(bit+1));
            int p=palette+4*data[start+index];
            double u=(x+.5)/64-.5,v=(y+.5)/64;
            double cap=Math.Sqrt(u*u/(.397*.397)+(v-.34)*(v-.34)/(.297*.297));
            double baseR=Math.Sqrt(u*u/(.432*.432)+(v-.65)*(v-.65)/(.32*.32));
            int alpha=(int)(255*Math.Min(1,Math.Max(0,(1-Math.Min(cap,baseR))*25.6)));
            image.SetPixel(x,y,Color.FromArgb(alpha,data[p+2],data[p+1],data[p]));
        }
        return image;
    }
    internal static void Load(string home){
        if(stick!=null && Array.IndexOf(faces,null)<0)return;
        try{
            byte[] data;
            using(var file=File.OpenRead(Path.Combine(home,@"game\GFX\FONTS.xmf"))){
                if(file.Length<40 || file.Length>1024*1024)return;
                using(var reader=new BinaryReader(file))data=reader.ReadBytes((int)file.Length);
            }
            if(Encoding.ASCII.GetString(data,0,4)!="XMF1")return;
            int count=Offset(data,16),tx=40+Offset(data,20)+Offset(data,24)+Offset(data,28),fx=tx+Offset(data,32);
            if(count>1024 || tx+4+16*count>fx || fx+4>data.Length ||
               Encoding.ASCII.GetString(data,tx,4)!="TXMF" || Encoding.ASCII.GetString(data,fx,4)!="FXMF")return;
            string[] tags={"cros","circ","squr","tria"};
            for(int i=0;i<count;i++){
                int entry=tx+4+i*16;
                string tag=Encoding.ASCII.GetString(data,entry+12,4);
                int index=Array.IndexOf(tags,tag);
                if(index<0 && tag!="stic")continue;
                int desc=tx+Offset(data,entry+4);
                if(desc+16>fx)continue;
                uint info=BitConverter.ToUInt32(data,desc+12);
                int start=fx+Offset(data,desc+4);
                if(index>=0 && faces[index]==null && ((info>>8)&127)==15 && ((info>>20)&255)==0x55)
                    faces[index]=Face(data,start);
                if(tag=="stic" && stick==null && ((info>>8)&127)==11 && ((info>>20)&255)==0x66){
                    int descPalette=tx+Offset(data,entry+8);
                    if(descPalette+8<=fx)stick=Stick(data,start,fx+Offset(data,descPalette+4));
                }
            }
        }catch(IOException){}catch(UnauthorizedAccessException){}catch(InvalidDataException){}catch(ArgumentException){}
    }

    static void KeyText(Graphics g,string text,float y,float size){
        using(var font=new Font("Arial",size,FontStyle.Bold,GraphicsUnit.Pixel))
        using(var brush=new SolidBrush(ink))
        using(var format=new StringFormat{Alignment=StringAlignment.Center,LineAlignment=StringAlignment.Center})
            g.DrawString(text,font,brush,new PointF(16,y),format);
    }
    static void Draw(Graphics g,PadButton key,int x,int y){
        var state=g.Save();
        g.TranslateTransform(x-16,y-16);
        using(var dark=new SolidBrush(ink))
        using(var light=new SolidBrush(bone))
        using(var rim=new Pen(Art.RGB(0x33302a),1.7f)){
            rim.LineJoin=LineJoin.Round;
            if(key<=PadButton.Y){
                int i=(int)key;
                if(ps && symbols[i]==null)symbols[i]=Controller.Symbol(i);
                var icon=ps?symbols[i]:faces[i];
                if(icon!=null)g.DrawImage(icon,0,0,32,32);
                else if(ps){
                    g.FillEllipse(Brushes.Black,1,1,30,30);
                    g.DrawEllipse(Pens.Gray,2,2,28,28);
                    Color[] tones={Color.LightSkyBlue,Color.Salmon,Color.HotPink,Color.Aquamarine};
                    using(var pen=new Pen(tones[i],2.7f)){
                        if(key==PadButton.A){g.DrawLine(pen,9,9,23,23);g.DrawLine(pen,9,23,23,9);}
                        if(key==PadButton.B)g.DrawEllipse(pen,8,8,16,16);
                        if(key==PadButton.X)g.DrawRectangle(pen,9,9,14,14);
                        if(key==PadButton.Y)g.DrawPolygon(pen,new[]{new Point(16,7),new Point(7,22),new Point(25,22)});
                    }
                }else{
                    var box=new Rectangle(2,2,28,28);
                    Color color=colors[(int)key];
                    using(var fill=new LinearGradientBrush(box,ControlPaintLight(color),color,64f))
                        g.FillEllipse(fill,box);
                    g.DrawEllipse(rim,box);
                    KeyText(g,key.ToString(),16,19);
                }
            }else if(key<=PadButton.RT){
                bool trigger=key>=PadButton.LT;
                var shape=new Point[]{new Point(2,15),new Point(5,9),new Point(10,6),new Point(27,6),
                    new Point(30,9),new Point(30,21),trigger?new Point(23,28):new Point(27,24),
                    new Point(8,trigger?26:24),new Point(2,21)};
                if(key==PadButton.RB || key==PadButton.RT)
                    for(int i=0;i<shape.Length;i++)shape[i].X=32-shape[i].X;
                g.FillPolygon(light,shape);g.DrawPolygon(rim,shape);
                KeyText(g,Label(key),trigger?16.5f:15,12);
            }else if(key<=PadButton.Right){
                g.FillRectangle(dark,10,1,12,30);g.FillRectangle(dark,1,10,30,12);
                g.FillRectangle(light,11,2,10,28);g.FillRectangle(light,2,11,28,10);
                g.TranslateTransform(16,16);
                // Each orientation keeps the same cross. Highlight the actual direction.
                PadButton[] directions={PadButton.Up,PadButton.Right,PadButton.Down,PadButton.Left};
                foreach(var direction in directions){
                    if(direction==key)Art.Fill(g,Art.Accent,-5,-14,10,10);
                    g.FillPolygon(key==direction?Brushes.White:dark,
                        new Point[]{new Point(0,-12),new Point(-3,-7),new Point(3,-7)});
                    g.RotateTransform(90);
                }
            }else if(key<=PadButton.Back){
                using(var path=new GraphicsPath()){
                    path.AddArc(2,7,10,10,180,90);path.AddArc(20,7,10,10,270,90);
                    path.AddArc(20,15,10,10,0,90);path.AddArc(2,15,10,10,90,90);
                    path.CloseFigure();
                    g.FillPath(light,path);g.DrawPath(rim,path);
                }
                if(ps){
                    for(int j=-1;j<=1;j++){
                        if(key==PadButton.Start)g.FillRectangle(dark,9,15+j*4,14,2);
                        else g.FillRectangle(dark,15+j*5,11+Math.Abs(j)*2,2,10-Math.Abs(j)*4);
                    }
                }else{
                    int tip=key==PadButton.Start?22:10;
                    g.FillPolygon(dark,new Point[]{new Point(tip,16),new Point(32-tip,11),new Point(32-tip,21)});
                }
            }else if(stick!=null)g.DrawImage(stick,0,0,32,32);
            else{
                g.FillEllipse(dark,2,11,28,20);g.DrawEllipse(Pens.DimGray,2,11,28,20);
                g.FillEllipse(Brushes.DimGray,4,3,24,18);g.DrawEllipse(Pens.Silver,4,3,24,18);
                g.FillEllipse(dark,8,6,16,12);
            }
        }
        g.Restore(state);
    }
    static Color ControlPaintLight(Color c){
        return Color.FromArgb(164+c.R/3,164+c.G/3,164+c.B/3);
    }
    internal static void Hint(Graphics g,int x,int y,PadButton key,string caption){
        Draw(g,key,x+16,y);
        if(caption.Length>0)Art.Text(g,caption,x+38,y-15,106,30,15,Art.Paper,true);
    }
    internal static void Binding(Graphics g,PadButton key,int center,int y){
        if(key<PadButton.Up){Draw(g,key,center,y);return;}
        string text=Label(key);
        Draw(g,key,center-28,y);
        Art.Text(g,text,center-6,y-15,68,30,15,Art.Paper,true);
    }
}
}

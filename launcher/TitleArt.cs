using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;

namespace EvilDead {
// The two covers use very different lettering. Keep the silhouettes in design
// coordinates so scaling the window never depends on a downloaded display font.
internal static class TitleArt {
    static Color C(int rgb) { return Art.RGB(rgb); }

    static void Contour(GraphicsPath path, params int[] xy) {
        var points=new Point[xy.Length/2];
        for(int i=0;i<points.Length;i++)points[i]=new Point(xy[2*i],xy[2*i+1]);
        path.AddPolygon(points);
    }

    // The outside letters sweep down on either side of the smaller title.
    static GraphicsPath BrushTitle() {
        var p=new GraphicsPath();
        Contour(p, 1,156, 12,116, 11,114, 19,93, 22,84, 20,87, 28,66, 29,55,
            33,52, 35,45, 55,41, 65,37, 70,38, 82,32, 86,34, 85,44, 87,54,
            82,51, 66,55, 54,58, 49,61, 43,81, 63,76, 77,70, 80,72, 77,76,
            80,75, 75,90, 68,93, 50,95, 39,101, 30,124, 47,117, 63,114,
            70,108, 73,115, 70,125, 72,133, 65,131, 52,133, 49,137, 35,138,
            23,143, 19,149, 17,146, 11,148);
        Contour(p, 95,26, 98,14, 105,10, 110,13, 109,21, 112,28, 110,37,
            110,57, 115,77, 124,61, 128,59, 143,27, 149,19, 154,18, 159,23,
            155,35, 157,33, 150,49, 144,54, 125,95, 113,121, 108,133, 104,135,
            100,126, 95,99, 93,94, 93,81, 89,68, 90,53, 94,45, 93,33);
        Contour(p, 136,125, 142,113, 140,115, 147,96, 159,68, 161,60, 159,55,
            166,46, 174,25, 179,17, 185,19, 188,22, 184,35, 179,43, 176,55,
            172,57, 165,82, 158,95, 155,113, 150,117, 149,124, 145,121);
        Contour(p, 164,122, 174,90, 180,81, 187,59, 191,53, 193,41, 197,37,
            199,19, 203,15, 206,5, 212,0, 217,4, 215,20, 212,24, 208,49,
            203,55, 199,72, 192,89, 192,95, 204,94, 212,90, 216,92, 225,86,
            222,100, 224,107, 219,112, 208,108, 204,110, 194,109, 186,114,
            177,113, 169,119);
        Contour(p, 238,23, 245,23, 249,20, 253,24, 274,25, 285,30, 289,37,
            300,59, 302,75, 303,92, 300,105, 293,113, 285,116, 276,115, 271,119,
            257,118, 249,129, 242,117, 244,109, 241,88, 242,58, 239,46, 241,40);
        Contour(p, 259,38, 266,37, 274,43, 280,55, 285,76, 284,94, 278,101,
            267,102, 261,97, 262,76, 258,53);
        Contour(p, 292,14, 299,10, 309,13, 313,11, 326,15, 339,14, 342,21,
            341,29, 344,35, 333,31, 323,27, 314,27, 317,43, 322,56, 342,58,
            350,55, 349,62, 354,73, 346,71, 330,72, 326,70, 335,99,
            339,101, 353,103, 360,99, 362,110, 363,120, 361,119, 356,121,
            341,117, 333,120, 323,117, 316,121, 316,111, 311,102, 313,101,
            307,76, 305,59, 301,55, 300,39, 294,29);
        Contour(p, 355,39, 361,37, 373,42, 376,40, 381,44, 382,51, 393,70,
            396,71, 409,102, 418,115, 418,121, 430,143, 427,148, 415,144,
            410,139, 404,140, 403,132, 396,117, 384,114, 387,131, 382,134,
            374,130, 366,131, 368,122, 365,99, 366,93, 361,70, 360,56);
        Contour(p, 375,67, 379,73, 391,104, 380,101);
        Contour(p, 393,44, 403,45, 412,51, 418,50, 430,58, 437,60, 453,77,
            466,95, 477,117, 480,130, 479,140, 475,144, 475,150, 464,150,
            458,148, 454,154, 449,148, 436,145, 435,137, 429,126, 429,120,
            415,94, 410,81, 402,73, 401,64);
        Contour(p, 421,70, 435,82, 450,105, 461,127, 460,135, 448,131,
            442,120, 439,110, 432,99);
        return p;
    }

    // The extended V and the high cross-cut A are the anchors of the 2005 title.
    static GraphicsPath CastTitle() {
        var p=new GraphicsPath();
        CastE(p,0);
        Contour(p, 51,16, 74,16, 71,21, 81,56, 93,21, 90,16, 114,16, 109,22,
            80,102, 56,22);
        Contour(p, 118,16, 144,16, 140,22, 140,78, 144,84, 118,84, 122,78, 122,22);
        Contour(p, 149,16, 176,16, 172,22, 172,69, 190,69, 195,64, 195,84,
            149,84, 153,78, 153,22);
        CastD(p,213);
        CastE(p,275);
        Contour(p, 326,84, 331,78, 358,0, 385,78, 390,84, 365,84, 367,79,
            364,71, 352,71, 349,79, 351,84);
        Contour(p, 358,40, 363,58, 353,58);
        CastD(p,395);
        return p;
    }
    static void CastE(GraphicsPath p,int x) {
        Contour(p, x,16, x+46,16, x+46,35, x+41,31, x+22,31, x+22,43,
            x+37,43, x+41,39, x+41,61, x+37,57, x+22,57, x+22,69, x+41,69,
            x+46,65, x+46,84, x,84, x+4,78, x+4,22);
    }
    static void CastD(GraphicsPath p,int x) {
        p.StartFigure();
        p.AddLine(x,16,x+19,16);
        p.AddBezier(x+19,16,x+69,16,x+69,84,x+19,84);
        p.AddLines(new[]{new Point(x+19,84),new Point(x,84),new Point(x+4,78),new Point(x+4,22)});
        p.CloseFigure();
        p.AddBezier(x+21,32,x+44,34,x+44,66,x+21,68);
        p.CloseFigure();
    }

    static void Fit(GraphicsPath p,float x,float y,float w,float h) {
        RectangleF src=p.GetBounds();
        using(var transform=new Matrix(w/src.Width,0,0,h/src.Height,
                    x-src.Left*w/src.Width,y-src.Top*h/src.Height))p.Transform(transform);
    }

    // Space outlines individually. A single stretched line crowds the I and T
    // and loses the two word breaks on the first line of the 2003 subtitle.
    static GraphicsPath LineOfType(string text,float tracking) {
        var p=new GraphicsPath(FillMode.Winding);
        using(var font=new Font("Palatino Linotype",120,FontStyle.Bold,GraphicsUnit.Pixel))
        using(var face=font.FontFamily){
            float x=0;
            foreach(char ch in text){
                if(ch==' '){x+=30;continue;}
                using(var glyph=new GraphicsPath()){
                    glyph.AddString(ch.ToString(),face,(int)FontStyle.Bold,120,
                                    PointF.Empty,StringFormat.GenericTypographic);
                    var bounds=glyph.GetBounds();
                    using(var shift=new Matrix(1,0,0,1,x-bounds.Left,0))glyph.Transform(shift);
                    p.AddPath(glyph,false);
                    x+=bounds.Width+tracking;
                }
            }
        }
        return p;
    }

    static void Edge(Graphics g,GraphicsPath p,Color color,float weight,float x=0,float y=0) {
        var state=g.Save();
        g.TranslateTransform(x,y);
        using(var pen=new Pen(color,weight)){
            pen.LineJoin=LineJoin.Round;
            g.DrawPath(pen,p);
        }
        g.Restore(state);
    }

    // Flecks of oxide stay inside the lettering, leaving the keyline intact.
    static void Patina(Graphics g,GraphicsPath p,int count,bool metal) {
        if(count==0)return;
        var box=p.GetBounds();
        var state=g.Save();
        g.SetClip(p,CombineMode.Intersect);
        var rng=new Random(metal?2005:2003);
        using(var brush=new SolidBrush(Color.Black)){
            for(int i=0;i<count;i++){
                float x=box.X+(float)rng.NextDouble()*box.Width;
                float y=box.Y+(float)rng.NextDouble()*box.Height;
                float z=(float)rng.NextDouble();
                float d=.34f+z*z*z*(metal?2.5f:1.55f);
                brush.Color=Color.FromArgb(rng.Next(20,metal?146:92),i%5==0?C(0xffecd1):C(0x290c03));
                g.FillRectangle(brush,x,y,d,d*.68f);
                if(i%13==0){
                    float length=d*(metal?2.4f:4f);
                    g.FillPolygon(brush,new[]{new PointF(x,y),new PointF(x+d,y+.3f),
                        new PointF(x+d*1.5f,y-length),new PointF(x+d*.5f,y-length*.4f)});
                    g.FillRectangle(brush,x+d*1.4f,y+d,.83f,d*.8f);
                }
            }
        }
        g.Restore(state);
    }

    static void Relief(Graphics g,GraphicsPath p,Color[] face,float[] stops,
                       float depth,int flecks,bool metal=false) {
        var r=p.GetBounds();
        var dark=C(0x170a06);
        var light=metal?C(0xffedbd):C(0xffecce);
        bool large=r.Height>80;
        // One dark edge against both the artwork and the black surround.
        Edge(g,p,Color.FromArgb(172,Color.Black),depth*1.8f,1,depth*.82f);
        Edge(g,p,dark,depth*1.5f,0,depth*.34f);
        Edge(g,p,metal?C(0x8b5624):C(0x682011),depth*1.17f);
        Edge(g,p,Color.FromArgb(large?211:142,light),depth*.68f,-.45f,-.78f);
        Edge(g,p,dark,depth*.50f);
        using(var ink=new LinearGradientBrush(r,face[0],face[face.Length-1],90)){
            ink.InterpolationColors=new ColorBlend { Colors=face,Positions=stops };
            if(!large)using(var pen=new Pen(ink,.66f)){
                pen.LineJoin=LineJoin.Round;
                g.DrawPath(pen,p);
            }
            g.FillPath(ink,p);
        }
        Patina(g,p,flecks,metal);
        if(!large)return;
        var state=g.Save();
        g.SetClip(p,CombineMode.Intersect);
        Edge(g,p,Color.FromArgb(114,light),depth*.54f,.45f,depth*.14f);
        Edge(g,p,Color.FromArgb(156,dark),depth*.64f,-.55f,-depth*.19f);
        g.Restore(state);
    }

    static void Boomstick(Graphics g) {
        using(var title=BrushTitle()){
            Fit(title,59,158,442,127);
            Relief(g,title,new[]{C(0x840b05),C(0xdf2310),C(0xfc3318),C(0x970803)},
                new[]{0f,.29f,.57f,1f},4.1f,7100);
        }
        using(var first=LineOfType("A FISTFUL OF",8))
        using(var second=LineOfType("BOOMSTICK",8)){
            var face=new[]{C(0xfffdf2),C(0xffecda),C(0xe47754),C(0x931607)};
            var stops=new[]{0f,.4f,.67f,1f};
            Fit(first,120,283,320,34);
            Fit(second,109,324,342,41);
            Relief(g,first,face,stops,3.4f,460);
            Relief(g,second,face,stops,3.6f,640);
        }
        Edition(g);
    }
    static void Regeneration(Graphics g) {
        using(var title=CastTitle()){
            Fit(title,61,220,446,122);
            Relief(g,title,new[]{C(0x7a3b15),C(0xd29344),C(0xffebc0),C(0xf9d796),C(0x72370e)},
                new[]{0f,.27f,.52f,.71f,1f},4.4f,7800,true);
        }
        using(var sub=LineOfType("REGENERATION",18)){
            Fit(sub,152,335,348,31);
            Relief(g,sub,new[]{C(0xf3a84c),C(0xffedb3),C(0xd38a3b),C(0x9a3818)},
                new[]{0f,.37f,.63f,1f},2.9f,650,true);
        }
    }

    static void Edition(Graphics g) {
        using(var sub=LineOfType("GROOVY EDITION",20)){
            Fit(sub,143,386,274,21);
            Relief(g,sub,new[]{C(0xfde7b1),C(0xffcf7b),C(0xc0823f)},new[]{0f,.56f,1f},1.5f,0,true);
        }
        using(var b=new SolidBrush(C(0xd19a50))){
            foreach(int sign in new[]{-1,1}){
                float x=280+sign*151;
                g.FillPolygon(b,new[]{new PointF(x,394),new PointF(280+sign*220,396),
                    new PointF(x,398),new PointF(x-sign*5,396)});
            }
        }
    }
    internal static void Header(Graphics g) {
        using(var p=BrushTitle())
        using(var b=new SolidBrush(Art.Paper)){
            Fit(p,81,10,123,33);
            g.FillPath(b,p);
        }
    }
    internal static void Draw(Graphics g,bool regen) {
        // Supersample the small highlights and texture on standard-DPI screens.
        // At higher scales draw the paths directly at the target resolution.
        using(var transform=g.Transform){
            if(transform.Elements[0]>=2){
                if(regen)Regeneration(g);else Boomstick(g);
                return;
            }
        }
        var area=new Rectangle(48,150,468,264);
        using(var layer=new Bitmap(area.Width*2,area.Height*2,PixelFormat.Format32bppPArgb)){
            using(var canvas=Graphics.FromImage(layer)){
                Art.Quality(canvas);
                canvas.ScaleTransform(2,2);
                canvas.TranslateTransform(-area.Left,-area.Top);
                if(regen)Regeneration(canvas);else Boomstick(canvas);
            }
            g.DrawImage(layer,area);
        }
    }
}
}

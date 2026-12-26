using System.Drawing;
using System.Drawing.Imaging;

namespace EvilDead {
internal static class TitleArt {
    static readonly Bitmap Boomstick=Art.Asset("boomstick-title");
    static readonly Bitmap Regeneration=Art.Asset("regeneration-title");

    // Source bounds include the original black shadows. The first two
    // lines overlap, so they must be drawn together.
    static readonly Rectangle Title=new Rectangle(261,96,1405,258);
    static readonly Rectangle TopLines=new Rectangle(256,90,1440,426);
    static readonly Rectangle Subtitle=new Rectangle(425,550,1096,165);
    static readonly Rectangle Edition=new Rectangle(410,725,1200,135);

    // Use the red channel to pick out the letters without their black
    // shadow in the small single-colour masthead.
    internal static void Header(Graphics g){
        using(var attr=new ImageAttributes()){
            attr.SetColorMatrix(new ColorMatrix{
                Matrix00=0, Matrix11=0, Matrix22=0, Matrix33=0, Matrix03=5,
                Matrix40=Art.Paper.R/255f, Matrix41=Art.Paper.G/255f, Matrix42=Art.Paper.B/255f
            });
            g.DrawImage(Boomstick,new Rectangle(80,17,114,21),
                Title.X,Title.Y,Title.Width,Title.Height,GraphicsUnit.Pixel,attr);
        }
    }
    static void Place(Graphics g,Bitmap art,Rectangle src,float x,float y,float width){
        var dest=new RectangleF(x,y,width,width*src.Height/src.Width);
        g.DrawImage(art,dest,src,GraphicsUnit.Pixel);
    }
    internal static void Draw(Graphics g,bool regen){
        if(regen){
            Place(g,Regeneration,new Rectangle(Point.Empty,Regeneration.Size),36,239,460);
            return;
        }
        // Centre the visible lettering, allowing for the shadow on the right.
        Place(g,Boomstick,TopLines,59,166,457);
        Place(g,Boomstick,Subtitle,85,298,398);
        Place(g,Boomstick,Edition,130,374,306);
        using(var brush=new SolidBrush(Art.RGB(0xd19a50))){
            foreach(int side in new[]{-1,1}){
                float x=280+side*163;
                g.FillPolygon(brush,new[]{new PointF(x,385.5f),new PointF(280+side*220,387.5f),
                    new PointF(x,389.5f),new PointF(x-side*5,387.5f)});
            }
        }
    }
}
}

// Compile at build time. Draw the tab and taskbar emblem at native icon sizes.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;

class MakeIcon {
    static void Main(string[] args) {
        int[] sizes = { 16, 24, 32, 48, 64, 128, 256 };
        using (var output = new BinaryWriter(File.Create(args[0]))) {
            output.Write((short)0); output.Write((short)1); output.Write((short)sizes.Length);
            int offset=6+16*sizes.Length;
            for (int i=0;i<sizes.Length;i++) {
                int n = sizes[i];
                using (var buf=new MemoryStream())
                using (var b=new Bitmap(n,n))
                using (var g=Graphics.FromImage(b)) {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    g.ScaleTransform(n/64f,n/64f);
                    g.FillEllipse(Brushes.Black,1,1,62,62);
                    using (var ink=new SolidBrush(Color.FromArgb(235,50,33))) {
                        Point[] pts={new Point(4,15),new Point(27,21),new Point(32,25),new Point(37,21),new Point(60,15),new Point(60,47),new Point(37,52),new Point(32,55),new Point(27,52),new Point(4,47)};
                        g.FillPolygon(ink,pts);
                    }
                    g.FillPolygon(Brushes.Black,new[]{new Point(30,22),new Point(34,22),new Point(32,48)});
                    using(var line=new Pen(Color.Black,3)){
                        g.DrawLines(line,new[]{new Point(13,41),new Point(20,28),new Point(20,45),new Point(12,30),new Point(24,36),new Point(13,41)});
                        g.DrawLines(line,new[]{new Point(39,32),new Point(53,27),new Point(46,35),new Point(53,40),new Point(40,43)});
                    }
                    b.Save(buf,System.Drawing.Imaging.ImageFormat.Png);
                    byte[] bytes=buf.ToArray();
                    output.Seek(6+16*i, SeekOrigin.Begin);
                    output.Write((byte)n);output.Write((byte)n);output.Write((short)0);
                    output.Write((short)1);output.Write((short)32);output.Write(bytes.Length);output.Write(offset);
                    output.Seek(offset,SeekOrigin.Begin);output.Write(bytes);offset+=bytes.Length;
                }
            }
        }
    }
}

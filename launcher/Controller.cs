using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

namespace EvilDead {
internal static class Controller {
    internal const int Xbox=1, DualShock=2, DualSense=3;
    [StructLayout(LayoutKind.Sequential)]
    internal struct Pad {
        public uint Packet;
        public ushort Buttons;
        public byte LT,RT;
        public short X,Y,RX,RY;
    }
    [DllImport("xinput1_4.dll")]static extern uint XInputGetState(uint port,out Pad state);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern IntPtr LoadLibraryExW(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll",ExactSpelling=true)]
    static extern IntPtr GetProcAddress(IntPtr lib,string name);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Read(out Pad state);
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int Face(IntPtr pixels,int id,int side);
    static readonly Read read;
    static readonly Face draw;
    static uint fallbackPort;
    static int nextScan;
    static Controller(){
        // Load only from the kit's bin folder. Keep XInput available when
        // running a standalone launcher build without the native companion.
        string path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"Data\bin\boomstick_pad.dll");
        IntPtr lib=LoadLibraryExW(path,IntPtr.Zero,0x800); // LOAD_LIBRARY_SEARCH_SYSTEM32
        if(lib==IntPtr.Zero)return;
        IntPtr get=GetProcAddress(lib,"ed_poll_pad"),face=GetProcAddress(lib,"ed_face_pixels");
        if(get!=IntPtr.Zero)read=(Read)Marshal.GetDelegateForFunctionPointer(get,typeof(Read));
        if(face!=IntPtr.Zero)draw=(Face)Marshal.GetDelegateForFunctionPointer(face,typeof(Face));
    }
    internal static bool Available {get{return read!=null && draw!=null;}}
    internal static int Poll(out Pad state){
        if(read!=null)return read(out state);
        if(nextScan>0){--nextScan;state=new Pad();return 0;}
        if(XInputGetState(fallbackPort,out state)==0)return Xbox;
        fallbackPort=(fallbackPort+1)%4;nextScan=4;
        return 0;
    }
    internal static Bitmap Symbol(int id){
        if(draw==null)return null;
        const int side=128;
        var image=new Bitmap(side,side,PixelFormat.Format32bppArgb);
        var bytes=image.LockBits(new Rectangle(0,0,side,side),ImageLockMode.WriteOnly,image.PixelFormat);
        bool ok;
        try{ok=bytes.Stride==4*side && draw(bytes.Scan0,id,side)!=0;}
        finally{image.UnlockBits(bytes);}
        if(ok)return image;
        image.Dispose();return null;
    }
}
}

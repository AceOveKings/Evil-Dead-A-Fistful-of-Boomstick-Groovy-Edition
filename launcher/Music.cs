using System;
using System.IO;
using System.Threading;
using System.Runtime.InteropServices;

namespace EvilDead {
// All cues use stereo 48 kHz Xbox ADPCM. Only the original launcher composition
// ships with the launcher. Read the two ambient playlists from the verified install.
internal sealed class Cue {
    readonly byte[] data;
    readonly int[] joins;
    int cursor, nextJoin;
    static readonly int[] steps = {
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,
        55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,
        279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,
        1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,
        3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,
        11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
    static readonly int[] shifts={-1,-1,-1,-1,2,4,6,8};
    public Cue(string root,int track){
        if(track==0){
            string path=Path.Combine(root,@"Data\AfterMidnight.adp");
            if(new FileInfo(path).Length!=4320000)throw new InvalidDataException();
            data=File.ReadAllBytes(path);
            joins=new int[0];
            return;
        }
        int level=track==1?1:3;
        string folder=Path.Combine(RecompLauncher.Storage??root,@"Boomstick\game\MUSIC\Level"+level);
        using(var header=new BinaryReader(File.OpenRead(Path.Combine(folder,"L"+level+"_Qt_a.xmh"))))
        using(var bank=File.OpenRead(Path.Combine(folder,level==1?"L1_Fail.xmb":"L3_Bo_CS.xmb"))){
            int blocks=level==1?9:8, count=level==1?10:8, bytes=level==1?446832:414720;
            if(header.ReadInt32()!=1 || header.ReadInt32()!=blocks ||
                header.ReadInt32()!=0 || header.ReadInt32()!=count)throw new InvalidDataException();
            header.BaseStream.Position=36+56*blocks;
            data=new byte[count*bytes];
            joins=new int[count];
            for(int i=0;i<count;i++){
                int index=header.ReadInt32(), start=header.ReadInt32(), size=header.ReadInt32();
                if(index<0 || index>=blocks || start<0 || size!=bytes || start>bank.Length-size)
                    throw new InvalidDataException();
                bank.Position=start;
                int copied=0;
                while(copied<bytes){
                    int n=bank.Read(data,i*bytes+copied,bytes-copied);
                    if(n==0)throw new EndOfStreamException();
                    copied+=n;
                }
                joins[i]=i*bytes;
            }
        }
    }
    public void Fill(short[] output){
        // One predictor and 63 deltas per channel. Words alternate left/right.
        for(int offset=0;offset<output.Length;offset+=128){
            for(int ch=0;ch<2;ch++){
                int p=cursor+4*ch;
                int sample=(short)(data[p]|(data[p+1]<<8)), index=Math.Min((int)data[p+2],88);
                output[offset+ch]=(short)sample;
                for(int n=0;n<63;n++){
                    int code=(data[p+8+(n/8)*8+(n%8)/2]>>(4*(n%2)))&15;
                    int s=steps[index];
                    int delta=(s>>3)+(code&1)*(s>>2)+((code>>1)&1)*(s>>1)+((code>>2)&1)*s;
                    sample=Math.Max(-32768,Math.Min(32767,sample+((code&8)==0?delta:-delta)));
                    index=Math.Max(0,Math.Min(88,index+shifts[code&7]));
                    output[offset+2*(n+1)+ch]=(short)sample;
                }
            }
            // Smooth the boundary between independently encoded game phrases.
            if(joins.Length!=0 && cursor==joins[nextJoin]){
                if(hasLast)for(int ch=0;ch<2;ch++){
                    int correction=last[ch]-output[offset+ch];
                    for(int n=0;n<64;n++){
                        int k=offset+2*n+ch;
                        output[k]=(short)Math.Max(-32768,Math.Min(32767,output[k]+correction*(64-n)/64));
                    }
                }
                nextJoin=(nextJoin+1)%joins.Length;
            }
            last[0]=output[offset+126];last[1]=output[offset+127];hasLast=true;
            cursor+=72;
            if(cursor==data.Length)cursor=0;
        }
    }
    bool hasLast;
    readonly short[] last=new short[2];
}

// Queue 32 ms chunks using a completion event. Gain applies to our PCM only.
// No system or game volume is changed and the launcher needs no installed codecs.
internal sealed class Music : IDisposable {
    [StructLayout(LayoutKind.Sequential,Pack=2)]
    struct Format {public ushort tag, channels;public uint rate, bytes;public ushort align, bits, extra;}
    [StructLayout(LayoutKind.Sequential)]
    struct Header {public IntPtr data;public uint length,recorded;public IntPtr user;public uint flags,loops;public IntPtr next,reserved;}
    [DllImport("winmm.dll")] static extern uint waveOutOpen(out IntPtr h,uint device,ref Format format,IntPtr callback,IntPtr instance,uint flags);
    [DllImport("winmm.dll")] static extern uint waveOutPrepareHeader(IntPtr h,IntPtr header,int size);
    [DllImport("winmm.dll")] static extern uint waveOutUnprepareHeader(IntPtr h,IntPtr header,int size);
    [DllImport("winmm.dll")] static extern uint waveOutWrite(IntPtr h,IntPtr header,int size);
    [DllImport("winmm.dll")] static extern uint waveOutReset(IntPtr h);
    [DllImport("winmm.dll")] static extern uint waveOutClose(IntPtr h);
    readonly string root;
    readonly AutoResetEvent signal=new AutoResetEvent(false);
    volatile bool stopping,failed;
    volatile int level;
    int track=-1;
    Thread output;
    Cue cue;
    public bool Failed {get{return failed;}}
    public Music(string folder){root=folder;}
    public void Set(int number,int volume){
        if(number!=track){Stop();cue=null;track=number;failed=false;}
        level=Math.Min(100,volume);
        if(level<=0){Stop();failed=false;return;}
        if(output!=null && output.IsAlive)return;
        stopping=failed=false;
        output=new Thread(Stream){IsBackground=true,Name="Launcher music"};
        output.Start();
    }
    public void Stop(){
        if(output==null)return;
        stopping=true;
        signal.Set();
        output.Join();
        output=null;
    }
    public void Dispose(){Stop();signal.Dispose();}
    void Stream(){
        IntPtr handle=IntPtr.Zero;
        IntPtr[] blocks=new IntPtr[4];
        int size=Marshal.SizeOf(typeof(Header)), prepared=0;
        int flag=Marshal.OffsetOf(typeof(Header),"flags").ToInt32();
        short[] samples=new short[1536*2];
        try{
            if(cue==null)cue=new Cue(root,track);
            if(stopping)return;
            var format=new Format{tag=1,channels=2,rate=48000,bytes=192000,align=4,bits=16};
            const uint Mapper=0xffffffff, CallbackEvent=0x50000;
            if(waveOutOpen(out handle,Mapper,ref format,signal.SafeWaitHandle.DangerousGetHandle(),IntPtr.Zero,CallbackEvent)!=0){
                handle=IntPtr.Zero;failed=true;return;
            }
            for(int i=0;i<blocks.Length;i++){
                blocks[i]=Marshal.AllocHGlobal(size+samples.Length*2);
                Header h=new Header{data=blocks[i]+size,length=(uint)samples.Length*2};
                Marshal.StructureToPtr(h,blocks[i],false);
                if(waveOutPrepareHeader(handle,blocks[i],size)!=0){failed=true;return;}
                prepared++;
            }
            float gain=0;
            int idx=0;
            const int InQueue=16;
            while(!stopping){
                var block=blocks[idx];
                if((Marshal.ReadInt32(block,flag)&InQueue)!=0){
                    if(!signal.WaitOne(2000)){failed=true;return;}
                    continue;
                }
                cue.Fill(samples);
                float target=level*.01f;
                target=target*target*.93f;
                for(int i=0;i<samples.Length;i+=2){
                    gain+=(target-gain)*.00042f;
                    samples[i]=(short)(samples[i]*gain);
                    samples[i+1]=(short)(samples[i+1]*gain);
                }
                Marshal.Copy(samples,0,block+size,samples.Length);
                if(waveOutWrite(handle,block,size)!=0){failed=true;return;}
                idx=(idx+1)%blocks.Length;
            }
        }catch(Exception){failed=true;}
        finally{
            if(handle!=IntPtr.Zero){
                waveOutReset(handle);
                for(int i=0;i<prepared;i++)waveOutUnprepareHeader(handle,blocks[i],size);
                waveOutClose(handle);
            }
            foreach(IntPtr block in blocks)if(block!=IntPtr.Zero)Marshal.FreeHGlobal(block);
        }
    }
}
}

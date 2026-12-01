using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

namespace VOFELO;

// Only the Media Foundation COM methods used by the RGB32 -> H.264 sink.
internal sealed unsafe class Mp4Writer : IDisposable
{
    [DllImport("mfplat")] private static extern int MFStartup(int version,int flags);
    [DllImport("mfplat")] private static extern int MFShutdown();
    [DllImport("mfplat")] private static extern int MFCreateMediaType(out nint type);
    [DllImport("mfplat")] private static extern int MFCreateSample(out nint sample);
    [DllImport("mfplat")] private static extern int MFCreateMemoryBuffer(int length,out nint buffer);
    [DllImport("mfreadwrite",CharSet=CharSet.Unicode,ExactSpelling=true)] private static extern int MFCreateSinkWriterFromURL(string url,nint stream,nint attributes,out nint sink);
    private nint sink;
    private int stream;
    private bool started;
    private static nint Slot(nint obj,int index)=> (*(nint**)obj)[index];
    private static void Check(int hr)=>Marshal.ThrowExceptionForHR(hr);
    private static void UInt(nint type,string key,int value)
    {
        var id=new Guid(key);
        Check(((delegate* unmanaged[Stdcall]<nint,Guid*,int,int>)Slot(type,21))(type,&id,value));
    }
    private static void Pair(nint type,string key,int a,int b)
    {
        var id=new Guid(key);
        Check(((delegate* unmanaged[Stdcall]<nint,Guid*,long,int>)Slot(type,22))(type,&id,((long)a<<32)|(uint)b));
    }
    private static void GuidValue(nint type,string key,string value)
    {
        var id=new Guid(key);var guid=new Guid(value);
        Check(((delegate* unmanaged[Stdcall]<nint,Guid*,Guid*,int>)Slot(type,24))(type,&id,&guid));
    }
    internal Mp4Writer(string path,int width,int height,int fps)
    {
        Check(MFStartup(0x20070,0));
        nint output=0,input=0;
        try
        {
            Check(MFCreateSinkWriterFromURL(path,0,0,out sink));
            void Configure(nint type,string format)
            {
                GuidValue(type,"48eba18e-f8c9-4687-bf11-0a74c9f96a8f","73646976-0000-0010-8000-00aa00389b71");
                GuidValue(type,"f7e34c9a-42e8-4714-b74b-cb29d72c35e5",format);
                Pair(type,"1652c33d-d6b2-4012-b834-72030849a37d",width,height);
                Pair(type,"c459a2e8-3d2c-4e44-b132-fee5156c7bb0",fps,1);
                Pair(type,"c6376a1e-8d0a-4027-be45-6d9a0ad39bb6",1,1);
                UInt(type,"e2724bb8-e676-4806-b4b2-a8d6efb44ccd",2);
            }
            Check(MFCreateMediaType(out output));
            Configure(output,"34363248-0000-0010-8000-00aa00389b71");
            UInt(output,"20332624-fb0d-4d9e-bd0d-cbf6786c102e",Math.Clamp(width*height*fps/4,500000,16000000));
            int index;
            Check(((delegate* unmanaged[Stdcall]<nint,nint,int*,int>)Slot(sink,3))(sink,output,&index));
            stream=index;
            Check(MFCreateMediaType(out input));
            Configure(input,"00000016-0000-0010-8000-00aa00389b71");
            UInt(input,"644b4e48-1e02-4516-b0eb-c01ca9d49ac6",width*4);
            Check(((delegate* unmanaged[Stdcall]<nint,int,nint,nint,int>)Slot(sink,4))(sink,stream,input,0));
            Check(((delegate* unmanaged[Stdcall]<nint,int>)Slot(sink,5))(sink));
            started=true;
        }
        catch { Dispose();throw; }
        finally { if(input!=0)Marshal.Release(input);if(output!=0)Marshal.Release(output); }
    }
    internal void Write(Bitmap image,long time,long duration)
    {
        nint sample=0,buffer=0;
        int stride=image.Width*4,length=stride*image.Height;
        try
        {
            Check(MFCreateMemoryBuffer(length,out buffer));
            byte* destination;
            Check(((delegate* unmanaged[Stdcall]<nint,byte**,int*,int*,int>)Slot(buffer,3))(buffer,&destination,null,null));
            try
            {
                var data=image.LockBits(new Rectangle(0,0,image.Width,image.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppRgb);
                try { for(int y=0;y<image.Height;y++)Buffer.MemoryCopy((byte*)data.Scan0+y*data.Stride,destination+y*stride,stride,stride); }
                finally {image.UnlockBits(data);}
            }
            finally { Check(((delegate* unmanaged[Stdcall]<nint,int>)Slot(buffer,4))(buffer)); }
            Check(((delegate* unmanaged[Stdcall]<nint,int,int>)Slot(buffer,6))(buffer,length));
            Check(MFCreateSample(out sample));
            Check(((delegate* unmanaged[Stdcall]<nint,nint,int>)Slot(sample,42))(sample,buffer));
            Check(((delegate* unmanaged[Stdcall]<nint,long,int>)Slot(sample,36))(sample,time));
            Check(((delegate* unmanaged[Stdcall]<nint,long,int>)Slot(sample,38))(sample,duration));
            Check(((delegate* unmanaged[Stdcall]<nint,int,nint,int>)Slot(sink,6))(sink,stream,sample));
        }
        finally { if(sample!=0)Marshal.Release(sample);if(buffer!=0)Marshal.Release(buffer); }
    }
    public void Dispose()
    {
        try { if(started)Check(((delegate* unmanaged[Stdcall]<nint,int>)Slot(sink,11))(sink)); }
        finally { started=false;if(sink!=0){Marshal.Release(sink);sink=0;}MFShutdown(); }
    }
}

using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Text;

namespace VOFELO;

// GDI+ quantizes and LZW-encodes a single image. Stream its image block and
// palette immediately so recording memory does not grow with the frame count.
internal sealed class GifWriter : IDisposable
{
    private readonly BinaryWriter output;
    private readonly MemoryStream encoded=new();
    internal GifWriter(string path,int width,int height)
    {
        output=new BinaryWriter(File.Create(path));
        output.Write(Encoding.ASCII.GetBytes("GIF89a"));
        output.Write((ushort)width);output.Write((ushort)height);
        output.Write(new byte[]{0x70,0,0,0x21,0xff,11});
        output.Write(Encoding.ASCII.GetBytes("NETSCAPE2.0"));
        output.Write(new byte[]{3,1,0,0,0});
    }
    internal void Write(Bitmap image,long time,long duration)
    {
        encoded.SetLength(0);
        image.Save(encoded,ImageFormat.Gif);
        var data=encoded.GetBuffer();
        int tableFlags=data[10], palette=13;
        int pos=13+((tableFlags&128)!=0?3*(2<<(tableFlags&7)):0);
        while(data[pos]==0x21)
        {
            pos+=2;
            while(data[pos]!=0)pos+=1+data[pos];
            pos++;
        }
        if(data[pos]!=0x2c)throw new InvalidDataException(UiText.Get("缺少 GIF 图像块"));
        int flags=data[pos+9], imageData=pos+10;
        if((flags&128)!=0){palette=imageData;tableFlags=flags;imageData+=3*(2<<(flags&7));}
        int delay=(int)((time+duration+50000)/100000-(time+50000)/100000);
        output.Write(new byte[]{0x21,0xf9,4,4});
        output.Write((ushort)Math.Clamp(delay,1,65535));
        output.Write((ushort)0);
        output.Write(data,pos,9);
        output.Write((byte)(0x80|(flags&0x40)|(tableFlags&7)));
        output.Write(data,palette,3*(2<<(tableFlags&7)));
        int end=imageData+1;
        while(data[end]!=0)end+=1+data[end];
        output.Write(data,imageData,end+1-imageData);
    }
    public void Dispose()
    {
        try {output.Write((byte)0x3b);}
        finally {output.Dispose();encoded.Dispose();}
    }
}

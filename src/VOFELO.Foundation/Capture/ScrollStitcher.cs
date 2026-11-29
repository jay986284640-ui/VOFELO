using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace VOFELO;

public enum ScrollAxis { Undecided, Vertical, Horizontal }
public enum StitchResult { Added, Unchanged, NoOverlap, Limit }

/// <summary>Matches translations against the last viewport in the assembled BGR32 image.</summary>
public sealed class ScrollStitcher
{
    private readonly int width, height;
    private sealed record Step(int Width,int Height,int[] ImageCorrections,int[] ReferenceCorrections);
    private readonly Stack<Step> sizes = new();
    private int[] pixels;
    private int[] previousFrame;
    private (ScrollAxis Axis,int Advance)? discardedPosition;
    public int Width { get; private set; }
    public int Height { get; private set; }
    public ScrollAxis Axis { get; private set; }
    public bool CanUndo => sizes.Count > 0;
    public int LastAdvance => CanUndo ? Math.Max(Width - sizes.Peek().Width, Height - sizes.Peek().Height) : 0;

    public ScrollStitcher(BitmapSource first)
    {
        width = Width = first.PixelWidth;
        height = Height = first.PixelHeight;
        pixels = Read(first);
        previousFrame = pixels;
    }

    public static int[] Read(BitmapSource bitmap)
    {
        var frame = new FormatConvertedBitmap(bitmap, PixelFormats.Bgr32, null, 0);
        var buffer = new int[checked(frame.PixelWidth * frame.PixelHeight)];
        frame.CopyPixels(buffer, frame.PixelWidth * 4, 0);
        return buffer;
    }

    public StitchResult Append(int[] frame,ScrollAxis requestedAxis=ScrollAxis.Undecided)
    {
        if (frame.Length != width * height) throw new ArgumentException("Frame dimensions changed.");
        if (frame.AsSpan().SequenceEqual(previousFrame))
        {
            discardedPosition=null;
            return StitchResult.Unchanged;
        }

        // Reject ambiguous matches (blank areas, repeated patterns) instead of duplicating content.
        int advance = 0;
        double best = 0, runnerUp = 0;
        ScrollAxis direction = ScrollAxis.Undecided;
        var motion=MotionBounds(frame);
        if(motion.IsEmpty)return StitchResult.NoOverlap;
        var anchors=MatchAnchors(frame,motion);
        var candidates=new List<(int Shift,ScrollAxis Axis,double Score)>();
        foreach (var axis in new[] { ScrollAxis.Vertical, ScrollAxis.Horizontal })
        {
            if (Axis != ScrollAxis.Undecided && Axis != axis) continue;
            if (requestedAxis != ScrollAxis.Undecided && requestedAxis != axis) continue;
            int extent = axis == ScrollAxis.Vertical ? motion.Height : motion.Width;
            int maxX=Math.Min(motion.Right,width-1),maxY=Math.Min(motion.Bottom,height-1);
            for (int shift = 1; shift <= extent - 8; shift++)
            {
                int dx = axis == ScrollAxis.Horizontal ? shift : 0;
                int dy = axis == ScrollAxis.Vertical ? shift : 0;
                double votes = 0;
                int samples = 0,edgeMatches=0;
                foreach(var point in anchors)
                {
                    if(point.X+dx>=maxX || point.Y+dy>=maxY)continue;
                    int at=point.Y*width+point.X, from=at+dy*width+dx;
                    int actual = frame[at] & 0xffffff;
                    int expected = previousFrame[from] & 0xffffff;
                    if(SimilarColor(expected,frame[from]))continue;
                    samples++;
                    if (SimilarColor(actual,expected) &&
                        SimilarColor(frame[at+1],previousFrame[from+1]) &&
                        SimilarColor(frame[at+width],previousFrame[from+width]))
                    {
                        votes+=actual==expected ? 1 : .95;
                        if(!SimilarColor(actual,frame[at+1]) || !SimilarColor(actual,frame[at+width]))edgeMatches++;
                    }
                }
                if (samples < 12 || edgeMatches<4) continue;
                double score = (double)votes / samples;
                if(score>=.70)candidates.Add((shift,axis,score));
                if (score > best)
                {
                    runnerUp = best;
                    best = score;
                    advance = shift;
                    direction = axis;
                }
                else runnerUp = Math.Max(runnerUp,score);
            }
        }
        if (advance == 0 || best < .75) return StitchResult.NoOverlap;
        if(best-runnerUp < (best<.80 ? .20 : .05))
        {
            // For repeated rows compare the pixels on which the competing
            // translations actually disagree, over exactly the same overlap.
            if(best<.80)return StitchResult.NoOverlap;
            var close=candidates.Where(c=>best-c.Score<.05).ToArray();
            if(close.Length>8)return StitchResult.NoOverlap;
            var winner=close.FirstOrDefault(a=>close.All(b=>a==b || Prefers(frame,motion,a.Shift,a.Axis,b.Shift,b.Axis)));
            if(winner.Shift==0)return StitchResult.NoOverlap;
            advance=winner.Shift;
            direction=winner.Axis;
        }
        // A repaint at the discarded scroll position is not a new scroll.
        if(discardedPosition==(direction,advance))return StitchResult.NoOverlap;
        int newWidth = Width + (direction == ScrollAxis.Horizontal ? advance : 0);
        int newHeight = Height + (direction == ScrollAxis.Vertical ? advance : 0);
        if ((long)newWidth * newHeight > 32_000_000 || Math.Max(newWidth,newHeight) > 30_000) return StitchResult.Limit;
        int oldWidth=Width,oldHeight=Height;
        bool horizontal=direction==ScrollAxis.Horizontal;
        int extentAlongAxis=horizontal ? width : height;
        int across=horizontal ? height : width;
        int Index(int along,int lane)=>horizontal ? lane*width+along : along*width+lane;
        bool StationaryLine(int start,int stride,int length)
        {
            int changed=0;
            for(int n=0;n<length;n++)
            {
                int i=start+n*stride;
                if(!SimilarColor(previousFrame[i],frame[i]) && ++changed>length/100)return false;
            }
            return true;
        }
        int alongStride=horizontal ? 1 : width, acrossStride=horizontal ? width : 1;
        int left=0,right=across;
        while(left<right && StationaryLine(Index(0,left),alongStride,extentAlongAxis))left++;
        while(right>left && StationaryLine(Index(0,right-1),alongStride,extentAlongAxis))right--;
        if(right==left)return StitchResult.NoOverlap;
        int head=0,end=extentAlongAxis;
        while(head<end && StationaryLine(Index(head,left),acrossStride,right-left))head++;
        while(end>head && StationaryLine(Index(end-1,left),acrossStride,right-left))end--;
        if(end-head<=advance)return StitchResult.NoOverlap;
        int seam=head+(end-head-advance)/2;
        var oldPixels=pixels;
        int oldOrigin=(oldHeight-height)*oldWidth+oldWidth-width;
        int[] referenceCorrections=Corrections(oldPixels,oldOrigin,oldWidth,previousFrame,0,width);
        Resize(newWidth, newHeight);
        int target = (Height - height) * Width + Width - width;
        int startX = direction == ScrollAxis.Horizontal ? seam : 0;
        int startY = direction == ScrollAxis.Vertical ? seam : 0;
        for (int y = startY; y < height; y++)
            Array.Copy(frame, y * width + startX, pixels, target + y * Width + startX, width - startX);
        if(!horizontal)
            RestoreOverlapScanlines(oldPixels,target,frame,left,right,head,end-advance,seam);
        // Keep stationary side panels once. Extend their background alongside
        // the growing document instead of repeating navigation labels.
        var colors=new Dictionary<int,int>();
        for(int lane=0;lane<across;lane++)
        {
            if(lane>=left && lane<right)continue;
            // With an even number of striped table rows scrolled, a margin
            // can match both at rest and at the document offset. Preserve its
            // actual pixels unless scrolling clearly contradicts that column.
            int conflicts=0;
            int overlap=end-head-advance;
            for(int a=head;a<end-advance;a++)
                if(!SimilarColor(frame[Index(a,lane)],previousFrame[Index(a+advance,lane)]))conflicts++;
            if(conflicts<=overlap/100)continue;
            colors.Clear();
            int background=frame[Index(end-1,lane)],most=0;
            for(int a=end-1;a>=head;a--)
            {
                int color=frame[Index(a,lane)];
                colors.TryGetValue(color,out int count);
                colors[color]=++count;
                if(count>most){ most=count; background=color; }
            }
            int previousExtent=horizontal ? oldWidth : oldHeight;
            for(int a=previousExtent-extentAlongAxis+advance+seam;a<previousExtent+advance;a++)
            {
                int dest=horizontal ? lane*Width+a : a*Width+lane;
                pixels[dest]=a<previousExtent ? oldPixels[horizontal ? lane*oldWidth+a : a*oldWidth+lane] : background;
            }
        }
        int retainedOrigin=(oldHeight-height)*Width+oldWidth-width;
        sizes.Push(new Step(oldWidth,oldHeight,Corrections(pixels,retainedOrigin,Width,oldPixels,oldOrigin,oldWidth),referenceCorrections));
        Axis = direction;
        discardedPosition=null;
        previousFrame = frame;
        return StitchResult.Added;
    }

    private static bool SimilarColor(int a,int b)=>Math.Abs((a&255)-(b&255))<=3 &&
        Math.Abs(((a>>8)&255)-((b>>8)&255))<=3 && Math.Abs(((a>>16)&255)-((b>>16)&255))<=3;

    private System.Drawing.Rectangle MotionBounds(int[] frame)
    {
        int left=width,top=height,right=-1,bottom=-1;
        for(int y=0;y<height;y++)
            for(int x=0;x<width;x++)
            {
                int i=y*width+x;
                if(SimilarColor(frame[i],previousFrame[i]))continue;
                left=Math.Min(left,x); right=Math.Max(right,x);
                top=Math.Min(top,y); bottom=y;
            }
        return right<left ? System.Drawing.Rectangle.Empty :
            System.Drawing.Rectangle.FromLTRB(left,top,right+1,bottom+1);
    }

    private List<System.Drawing.Point> MatchAnchors(int[] frame,System.Drawing.Rectangle motion)
    {
        // A fixed sampling grid can land entirely between glyphs in a table.
        // Pick a changed edge per cell, spread over the scrolling pane.
        var points=new List<System.Drawing.Point>();
        int cellWidth=Math.Max(1,(motion.Width+47)/48),cellHeight=Math.Max(1,(motion.Height+39)/40);
        for(int top=motion.Top;top<motion.Bottom;top+=cellHeight)
            for(int left=motion.Left;left<motion.Right;left+=cellWidth)
            {
                int best=-1;
                System.Drawing.Point point=default;
                int bottom=Math.Min(height-1,Math.Min(top+cellHeight,motion.Bottom));
                int right=Math.Min(width-1,Math.Min(left+cellWidth,motion.Right));
                for(int y=top;y<bottom;y++)
                    for(int x=left;x<right;x++)
                    {
                        int i=y*width+x,color=frame[i];
                        if(SimilarColor(color,previousFrame[i]))continue;
                        int contrast=ColorDistance(color,frame[i+1])+ColorDistance(color,frame[i+width]);
                        if(contrast<=best)continue;
                        best=contrast; point=new System.Drawing.Point(x,y);
                    }
                if(best>=0)points.Add(point);
            }
        return points;
    }

    private static int ColorDistance(int a,int b)=>Math.Abs((a&255)-(b&255))+
        Math.Abs(((a>>8)&255)-((b>>8)&255))+Math.Abs(((a>>16)&255)-((b>>16)&255));

    private bool Prefers(int[] frame,System.Drawing.Rectangle bounds,int a,ScrollAxis axisA,int b,ScrollAxis axisB)
    {
        int ax=axisA==ScrollAxis.Horizontal?a:0,ay=a-ax;
        int bx=axisB==ScrollAxis.Horizontal?b:0,by=b-bx;
        int votesA=0,votesB=0;
        for(int y=bounds.Top;y<bounds.Bottom-Math.Max(ay,by);y++)
            for(int x=bounds.Left;x<bounds.Right-Math.Max(ax,bx);x++)
            {
                int i=y*width+x,color=frame[i];
                if(SimilarColor(color,previousFrame[i]))continue;
                bool matchesA=SimilarColor(color,previousFrame[i+ay*width+ax]);
                bool matchesB=SimilarColor(color,previousFrame[i+by*width+bx]);
                if(matchesA==matchesB)continue;
                if(matchesA)votesA++; else votesB++;
            }
        if(votesA>=12 && votesA>4L*votesB)return true;
        // A tiny matching tail in a tiled background should not outweigh
        // an equally exact match covering nearly the entire viewport.
        int extent=axisA==ScrollAxis.Vertical ? bounds.Height : bounds.Width;
        return votesB==0 && axisA==axisB && a<=extent/8 && extent-b<=extent/6;
    }

    private void RestoreOverlapScanlines(int[] retained,int origin,int[] frame,int left,int right,int first,int end,int seam)
    {
        // Only use actual pixels from the other exposure. A document divider
        // appears at the same registered position in both and must survive.
        for(int y=first+1;y<end-1;y++)
        {
            int current=y*width, prior=origin+current;
            bool fromNew=y>=seam;
            var chosen=fromNew ? frame : retained;
            var other=fromNew ? retained : frame;
            int row=fromNew ? current : prior;
            int alternate=fromNew ? prior : current;
            int evidence=0;
            for(int x=left;x<right;x++)
            {
                int p=chosen[row+x]&0xffffff;
                if((p&255)>24 || ((p>>8)&255)>24 || (p>>16)>24)break;
                if(!SimilarColor(p,other[alternate+x]) &&
                    SimilarColor(chosen[row-width+x],other[alternate-width+x]) &&
                    SimilarColor(chosen[row+width+x],other[alternate+width+x]))evidence++;
                if(x==right-1 && evidence>(right-left)/2)
                    Array.Copy(other,alternate+left,pixels,prior+left,right-left);
            }
        }
    }

    // Store differing runs only. Most pixels of the displaced viewport are
    // already present in the composite at their original screen positions.
    private int[] Corrections(int[] basis,int basisOrigin,int stride,int[] original,int originalOrigin,int originalStride)
    {
        var runs=new List<int>();
        for(int y=0;y<height;y++)
        {
            int row=basisOrigin+y*stride;
            int source=originalOrigin+y*originalStride;
            int countIndex=-1;
            for(int x=0;x<width;x++)
            {
                int index=y*width+x;
                if(basis[row+x]==original[source+x]) { countIndex=-1; continue; }
                if(countIndex<0) { runs.Add(index); countIndex=runs.Count; runs.Add(0); }
                runs[countIndex]++;
                runs.Add(original[source+x]);
            }
        }
        return runs.ToArray();
    }

    private void Resize(int w, int h)
    {
        var next = new int[w * h];
        for (int y = 0; y < Math.Min(Height, h); y++)
            Array.Copy(pixels, y * Width, next, y * w, Math.Min(w, Width));
        pixels = next;
        Width = w;
        Height = h;
    }

    public void Undo(bool waitForScroll=false)
    {
        if (!sizes.TryPop(out var size)) return;
        int advance=Math.Max(Width-size.Width,Height-size.Height);
        if(discardedPosition is {} last && last.Axis==Axis)advance+=last.Advance;
        discardedPosition=waitForScroll ? (Axis,advance) : null;
        Resize(size.Width, size.Height);
        int origin=(Height-height)*Width+Width-width;
        var imageRuns=size.ImageCorrections;
        for(int i=0;i<imageRuns.Length;)
        {
            int start=imageRuns[i++],count=imageRuns[i++];
            Array.Copy(imageRuns,i,pixels,origin+(start/width)*Width+start%width,count);
            i+=count;
        }
        previousFrame = new int[width * height];
        for (int y=0; y<height; y++)
            Array.Copy(pixels,(Height-height+y)*Width+Width-width,previousFrame,y*width,width);
        var runs=size.ReferenceCorrections;
        for(int i=0;i<runs.Length;)
        {
            int start=runs[i++],count=runs[i++];
            Array.Copy(runs,i,previousFrame,start,count);
            i+=count;
        }
        if (!CanUndo) Axis = ScrollAxis.Undecided;
    }

    public BitmapSource Snapshot()
    {
        var result = BitmapSource.Create(Width, Height, 96, 96, PixelFormats.Bgr32, null, pixels, Width * 4);
        result.Freeze();
        return result;
    }
}

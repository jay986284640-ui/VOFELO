using System;
using System.Linq;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using VOFELO;

internal static class ScrollStitchChecks
{
    internal static void CheckAutoScroll(bool fullscreen=false)
    {
        var app=new System.Windows.Application { ShutdownMode=System.Windows.ShutdownMode.OnExplicitShutdown };
        app.Resources.MergedDictionaries.Add(new VOFELO.Palette());
        app.Resources.MergedDictionaries.Add(new System.Windows.ResourceDictionary {
            Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative) });
        var desktop=new System.Windows.Window { WindowStyle=System.Windows.WindowStyle.None,Width=240,Height=200,
            WindowStartupLocation=System.Windows.WindowStartupLocation.CenterScreen,Topmost=true };
        if(fullscreen)desktop.WindowState=System.Windows.WindowState.Maximized;
        desktop.Show();
        var origin=desktop.PointToScreen(new System.Windows.Point(10,10));
        var region=new System.Drawing.Rectangle((int)origin.X,(int)origin.Y,120,90);
        if(fullscreen)region=System.Windows.Forms.Screen.FromPoint(region.Location).Bounds;
        int vertical=0,horizontal=0;
        void DrawPage(int offset)
        {
            const int side=96;
            int rows=fullscreen?region.Height+64:side;
            var pixels=new int[side*rows];
            for(int y=0;y<rows;y++)
                for(int x=0;x<side;x++)
                {
                    int tx=fullscreen?x:(x+offset)%side, ty=fullscreen?(y+offset)%rows:y;
                    uint hash=unchecked((uint)(tx*73856093 ^ ty*19349663));
                    pixels[y*side+x]=(int)((hash^(hash>>8))&0xffffff);
                }
            var tile=BitmapSource.Create(side,rows,96,96,PixelFormats.Bgr32,null,pixels,side*4);
            var dpi=VisualTreeHelper.GetDpi(desktop);
            desktop.Background=new ImageBrush(tile) { TileMode=TileMode.Tile,ViewportUnits=BrushMappingMode.Absolute,
                Viewport=new System.Windows.Rect(0,0,side/dpi.DpiScaleX,rows/dpi.DpiScaleY) };
        }
        void Pump(int milliseconds)
        {
            var frame=new System.Windows.Threading.DispatcherFrame();
            var timer=new System.Windows.Threading.DispatcherTimer {Interval=TimeSpan.FromMilliseconds(milliseconds)};
            timer.Tick+=(_,_)=>{timer.Stop();frame.Continue=false;};
            timer.Start();
            System.Windows.Threading.Dispatcher.PushFrame(frame);
        }
        DrawPage(0);
        Pump(250);
        var source=(System.Windows.Interop.HwndSource)System.Windows.PresentationSource.FromVisual(desktop);
        source.AddHook((IntPtr hwnd,int message,IntPtr w,IntPtr l,ref bool handled)=>{
            if(message==0x020A && ((int)w>>16)==-120)
            {
                vertical++;
                if(fullscreen && vertical<=4)DrawPage(vertical*8);
            }
            if(message==0x020E && ((int)w>>16)==120)
            {
                horizontal++;
                if(horizontal==1)
                {
                    desktop.Background=Brushes.Black;
                    var repaint=new System.Windows.Threading.DispatcherTimer {Interval=TimeSpan.FromMilliseconds(650)};
                    repaint.Tick+=(_,_)=>{repaint.Stop();DrawPage(8);};
                    repaint.Start();
                }
                else if(horizontal<=4)DrawPage(horizontal*8);
            }
            return IntPtr.Zero;
        });
        var type=typeof(EditorWindow).Assembly.GetType("VOFELO.LongCaptureWindow")!;
        var bitmap=CaptureWindow.Grab(region);
        Action<BitmapSource> ignore=_=>{};
        var capture=(System.Windows.Window)Activator.CreateInstance(type,region,bitmap,ignore,ignore)!;
        capture.Show();
        var actions=(System.Windows.Controls.StackPanel)((System.Windows.Controls.DockPanel)capture.Content).Children[0];
        var toggles=actions.Children.OfType<System.Windows.Controls.Primitives.ToggleButton>().ToArray();
        void CheckHighlight(string? active)
        {
            foreach(var toggle in toggles)
            {
                toggle.ApplyTemplate();
                var frame=(System.Windows.Controls.Border)toggle.Template.FindName("Frame",toggle);
                bool expected=Equals(toggle.ToolTip,active);
                if(toggle.IsChecked!=expected || (((SolidColorBrush)frame.Background).Color==Palette.Accent.Color)!=expected)
                    throw new Exception($"Incorrect scroll highlight for {toggle.ToolTip}");
            }
        }
        void Click(string label)
        {
            var button=toggles.Single(b=>Equals(b.ToolTip,label));
            button.RaiseEvent(new System.Windows.RoutedEventArgs(System.Windows.Controls.Button.ClickEvent));
        }
        void WaitForStop(int timeoutMs)
        {
            var watch=System.Diagnostics.Stopwatch.StartNew();
            while(toggles.Any(toggle=>toggle.IsChecked==true) && watch.ElapsedMilliseconds<timeoutMs)
                Pump(50);
            CheckHighlight(null);
        }
        CheckHighlight(null);
        if(fullscreen)
        {
            // Exercise desktops where Windows cannot exclude the overlapping preview panel.
            type.GetField("hidePanelForSample",System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic)!.SetValue(capture,true);
            var down=toggles.Single(b=>Equals(b.ToolTip,"纵向滚动"));
            if(!down.IsEnabled)throw new Exception("Full-screen vertical scroll is disabled");
            Click("纵向滚动");
            CheckHighlight("纵向滚动");
            WaitForStop(7000);
            var result=(ScrollStitcher)type.GetField("stitcher",System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic)!.GetValue(capture)!;
            capture.Close();
            desktop.Close();
            if(vertical<4 || result.Height!=region.Height+32)
                throw new Exception($"Full-screen vertical scroll failed: ticks={vertical}, added height={result.Height-region.Height}");
            Console.WriteLine("PASS full-screen automatic downward scroll with overlapping capture controls");
            return;
        }
        Click("纵向滚动"); CheckHighlight("纵向滚动");
        Pump(330);
        Click("纵向滚动"); CheckHighlight(null);
        Click("横向滚动");
        CheckHighlight("横向滚动");
        WaitForStop(6200);
        var stitched=(ScrollStitcher)type.GetField("stitcher",System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic)!.GetValue(capture)!;
        capture.Close();
        desktop.Close();
        if(vertical!=1 || horizontal!=7 || stitched.Width!=region.Width+32)
            throw new Exception($"Unexpected continuous scrolling: vertical={vertical}, horizontal={horizontal}, width={stitched.Width}");
        Console.WriteLine("PASS one click stitches four horizontal scrolls across a delayed repaint and stops at the edge");
    }
    internal static void Run()
    {
        CheckScrollingTable();
        const int width = 64, height = 48;
        int Pixel(int x, int y) => (x * 31337 + y * 97) & 0xffffff;
        int[] Frame(int x, int y) => Enumerable.Range(0,width*height)
            .Select(i => Pixel(x+i%width,y+i/width)).ToArray();
        foreach (bool horizontal in new[] { false, true })
        {
            var first = BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,Frame(0,0),width*4);
            var stitcher = new ScrollStitcher(first);
            var next = Frame(horizontal ? 13 : 0, horizontal ? 0 : 13);
            if (stitcher.Append(next) != StitchResult.Added || stitcher.Append(next) != StitchResult.Unchanged ||
                stitcher.Append(Frame(500,500)) != StitchResult.NoOverlap) throw new Exception("Unexpected stitch result");
            var pixels = ScrollStitcher.Read(stitcher.Snapshot());
            if (pixels.Where((p,i) => p != Pixel(i%stitcher.Width,i/stitcher.Width)).Any()) throw new Exception("Incorrect stitched pixels");
            stitcher.Undo();
            if (stitcher.CanUndo || stitcher.Width != width || stitcher.Height != height || stitcher.Axis != ScrollAxis.Undecided)
                throw new Exception("Incorrect undo");

            int[] View(int offset,int viewWidth,int viewHeight)
            {
                var view=new int[viewWidth*viewHeight];
                for(int y=0;y<viewHeight;y++)
                    for(int x=0;x<viewWidth;x++)
                    {
                        int position=horizontal?x:y,extent=horizontal?viewWidth:viewHeight;
                        view[y*viewWidth+x]=position<5 ? 0x223344 : position>=extent-6 ? 0x998877 :
                            Pixel(horizontal?x+offset:x,horizontal?y:y+offset);
                    }
                return view;
            }
            var decorated=new ScrollStitcher(BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,View(0,width,height),width*4));
            void CheckImage(int offset)
            {
                int w=width+(horizontal?offset:0),h=height+(horizontal?0:offset);
                if(decorated.Width!=w || decorated.Height!=h ||
                    !ScrollStitcher.Read(decorated.Snapshot()).SequenceEqual(View(0,w,h)))
                    throw new Exception($"Fixed edges or seam corrupted at offset {offset}, horizontal={horizontal}");
            }
            void Advance(int offset)
            {
                if(decorated.Append(View(offset,width,height))!=StitchResult.Added)
                    throw new Exception($"Failed to align decorated viewport at {offset}");
                CheckImage(offset);
            }
            Advance(8); Advance(19); Advance(26);
            decorated.Undo(); CheckImage(19);
            if(decorated.Append(View(19,width,height))!=StitchResult.Unchanged)
                throw new Exception("Undo must restore the exact reference viewport");
            decorated.Undo(); CheckImage(8);
            Advance(17); Advance(30);
            var animated=View(41,width,height);
            for(int i=0;i<animated.Length;i++)
            {
                int x=i%width,y=i/width;
                // A live widget changes independently; text elsewhere has slight colour drift.
                if(x>=20 && x<35 && y<20) animated[i]=0x706050+i;
                else if(i%3==0) animated[i]^=0x010101;
            }
            if(decorated.Append(animated)!=StitchResult.Added || decorated.LastAdvance!=11)
                throw new Exception("Local animation and minor render differences broke alignment");
            decorated.Undo(waitForScroll:true); CheckImage(30);
            animated[width*12]^=0x101010;
            if(decorated.Append(animated)!=StitchResult.NoOverlap)
                throw new Exception("A repaint at the discarded offset must not redo the last join");
            Advance(36);
            var stripes=Enumerable.Range(0,width*height)
                .Select(i=>(horizontal?i%width:i/width)%6*0x202020).ToArray();
            var repeated=new ScrollStitcher(BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,stripes,width*4));
            var shiftedStripes=stripes.Select(p=>(p+0x202020)%(6*0x202020)).ToArray();
            if(repeated.Append(shiftedStripes)!=StitchResult.NoOverlap || repeated.CanUndo)
                throw new Exception("Ambiguous repeated stripes must not extend the capture");

            // A tall sticky title pushes the valid seam below the midpoint.
            // The fixed navigation rail has icons all the way down the viewport.
            int extent=horizontal?width:height;
            int[] Browser(int offset,bool composite)
            {
                int w=width+(horizontal && composite?offset:0),h=height+(!horizontal && composite?offset:0);
                var page=new int[w*h];
                for(int y=0;y<h;y++)
                    for(int x=0;x<w;x++)
                    {
                        int a=horizontal?x:y,lane=horizontal?y:x;
                        int end=composite?extent+offset:extent;
                        if(lane<10 || lane>=(horizontal?height:width)-6)
                            page[y*w+x]=a<extent && a%7==2 ? 0xcc7733 : 0x445566;
                        else if(a<extent/2)page[y*w+x]=Pixel(lane,a)^0x888888;
                        else if(a>=end-3)page[y*w+x]=Pixel(lane,end-a)^0xeeeeee;
                        else page[y*w+x]=Pixel(lane,a+(composite?0:offset));
                    }
                return page;
            }
            var browser=new ScrollStitcher(BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,Browser(0,false),width*4));
            void CheckBrowser(int offset)
            {
                if(!ScrollStitcher.Read(browser.Snapshot()).SequenceEqual(Browser(offset,true)))
                    throw new Exception($"Duplicated browser chrome at offset {offset}, horizontal={horizontal}");
            }
            foreach(int offset in new[]{6,14,19})
            {
                if(browser.Append(Browser(offset,false))!=StitchResult.Added)throw new Exception("Sticky page failed to align");
                CheckBrowser(offset);
            }
            browser.Undo(); CheckBrowser(14);
            browser.Undo(); CheckBrowser(6);
            if(browser.Append(Browser(16,false))!=StitchResult.Added)throw new Exception("Failed to resume sticky page");
            CheckBrowser(16);
        }
        int[] Page(int offset)
        {
            var page = Frame(0,offset);
            Array.Fill(page,0x123456,0,width*5);
            page[width*12+4]=offset;
            return page;
        }
        var headerPage = BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,Page(0),width*4);
        int[] RuledPage(int offset)
        {
            var rendered=Frame(0,offset);
            Array.Clear(rendered,(28-offset)*width,width);
            return rendered;
        }
        var firstExposure=RuledPage(0);
        Array.Clear(firstExposure,16*width,width);
        var scanlines=new ScrollStitcher(BitmapSource.Create(width,height,96,96,PixelFormats.Bgr32,null,firstExposure,width*4));
        var secondExposure=RuledPage(8);
        Array.Clear(secondExposure,24*width,width);
        if(scanlines.Append(secondExposure)!=StitchResult.Added ||
            ScrollStitcher.Read(scanlines.Snapshot()).Where((p,i)=>p!=(i/width==28 ? 0 : Pixel(i%width,i/width))).Any())
            throw new Exception("A transient scanline leaked into the join or the page divider was lost");
        scanlines.Undo();
        if(!ScrollStitcher.Read(scanlines.Snapshot()).SequenceEqual(firstExposure))
            throw new Exception("Undo must restore the original exposure");
        var scrolling = new ScrollStitcher(headerPage);
        foreach (int offset in new[]{7,14,21})
            if(scrolling.Append(Page(offset))!=StitchResult.Added || scrolling.Height!=height+offset)
                throw new Exception("Preview failed to grow with fixed header and changing content");
        Console.WriteLine("PASS horizontal and vertical pixel alignment, fixed leading/trailing edges, duplicate, mismatch, consecutive undo and resume at new offsets");
    }

    private static void CheckScrollingTable()
    {
        const int w=640,rowHeight=35,header=150,body=200,footer=94;
        var visual=new DrawingVisual();
        using(var dc=visual.RenderOpen())
        {
            for(int row=0;row<12;row++)
            {
                dc.DrawRectangle(row%2==0 ? Brushes.White : Brushes.WhiteSmoke,null,new System.Windows.Rect(0,row*rowHeight,w,rowHeight));
                var text=new FormattedText($"Record {row:D2}                         Office {row%3}                     Employee {117*row}",
                    System.Globalization.CultureInfo.InvariantCulture,System.Windows.FlowDirection.LeftToRight,
                    new Typeface("Segoe UI"),16,Brushes.Black,1);
                dc.DrawText(text,new System.Windows.Point(24,row*rowHeight+7));
            }
        }
        var table=new RenderTargetBitmap(w,rowHeight*12,96,96,PixelFormats.Pbgra32);
        table.Render(visual);
        var rows=ScrollStitcher.Read(table);
        int[] Page(int offset,int visibleHeight)
        {
            var page=new int[w*(header+visibleHeight+footer)];
            Array.Fill(page,0xcccccc);
            Array.Copy(rows,offset*w,page,header*w,visibleHeight*w);
            return page;
        }
        var first=BitmapSource.Create(w,header+body+footer,96,96,PixelFormats.Bgr32,null,Page(0,body),w*4);
        foreach(var offsets in new[]{new[]{35,70,105,140},new[]{70,140},new[]{1,73,123,150}})
        {
            var stitcher=new ScrollStitcher(first);
            foreach(int offset in offsets)
            {
                var result=stitcher.Append(Page(offset,body),ScrollAxis.Vertical);
                if(result!=StitchResult.Added ||
                    !ScrollStitcher.Read(stitcher.Snapshot()).SequenceEqual(Page(0,body+offset)))
                    throw new Exception($"Nested table failed pixel comparison at {offset}: {result}, stitched height {stitcher.Height}");
            }
        }
        Console.WriteLine("PASS scrolling table preserves text, stripes and fixed surroundings at whole-row and partial-row offsets");
    }
}

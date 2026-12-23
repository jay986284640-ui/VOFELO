using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using VOFELO;

internal static class PluginChecks
{
    internal static void CheckServicesPage()
    {
        var app=new App();app.InitializeComponent();
        var temp=Directory.CreateTempSubdirectory();Storage.Root=temp.FullName;
        try
        {
            var catalog=new PluginCatalog();
            catalog.Services.Add(new PluginInstance {Name="测试翻译插件",Kind="translate",Enabled=true});
            catalog.Services.Add(new PluginInstance {Name="测试识别插件",Kind="recognize",Enabled=true});
            catalog.Services.Add(new PluginInstance {Name="测试语音插件",Kind="tts",Enabled=true});
            catalog.Save();
            var main=new MainWindow();main.OpenSettings();
            var window=app.Windows.OfType<Window>().Single(w=>w.IsVisible);
            var navigation=((DockPanel)window.Content).Children.OfType<TabControl>().Single();
            var tab=navigation.Items.OfType<TabItem>().Single(t=>Equals(t.Tag,"外接服务"));navigation.SelectedItem=tab;
            var page=(FrameworkElement)tab.Content;window.UpdateLayout();
            static System.Collections.Generic.IEnumerable<DependencyObject> Children(DependencyObject node)
            {
                for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);i++){
                    var child=VisualTreeHelper.GetChild(node,i);yield return child;foreach(var desc in Children(child))yield return desc;
                }
            }
            Button Find(string name)=>Children(page).OfType<Button>().Single(b=>System.Windows.Automation.AutomationProperties.GetName(b)==name);
            void Click(string name){var b=Find(name);b.RaiseEvent(new RoutedEventArgs(Button.ClickEvent,b));window.UpdateLayout();}
            bool Shows(string name)=>Children(page).OfType<TextBlock>().Any(t=>t.Text==name);
            if(!Shows("测试翻译插件") || Shows("LLM 翻译"))throw new Exception("Wrong translation list");
            Click("文字识别");
            if(!Shows("测试识别插件") || Shows("测试翻译插件"))throw new Exception("Wrong category contents");
            if (!Shows("⚠") || Find("配置插件 测试识别插件").IsEnabled)
                throw new Exception("Missing plugin should show a warning and prevent opening a broken form");
            Click("禁用 测试识别插件");
            if(PluginCatalog.Load().Services.Single(service=>service.Kind=="recognize").Enabled)throw new Exception("Row action did not persist");
            Click("删除 测试识别插件");
            if (PluginCatalog.Load().Services.Any(service => service.Kind == "recognize"))
                throw new Exception("Unavailable plugin could not be removed");
            Console.WriteLine("PASS missing plugin warning and disable/remove actions");
            Click("语音合成");
            if(!Shows("测试语音插件") || Shows("Windows 系统语音") || !Find("添加插件").IsVisible)throw new Exception("Wrong speech list or missing import action");
            window.Close();
            Console.WriteLine("PASS embedded service categories, row toggle persistence and add button");
        }
        finally{temp.Delete(true);}
    }
    internal static void Run(string? paddlePackage)
    {
        var app=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
        app.Resources.MergedDictionaries.Add(new ResourceDictionary {Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative)});
        var temp=Directory.CreateTempSubdirectory();
        Storage.Root=temp.FullName;
        try
        {
            var src=Directory.CreateDirectory(Path.Combine(temp.FullName,"src")).FullName;
            var cache=Directory.CreateDirectory(Path.Combine(temp.FullName,"cache")).FullName;
            foreach(var (kind,script,expected) in new[]{
                ("recognize","async function recognize(image, lang, {config}) { return config.prefix + lang; }","test-en"),
                ("translate","async function translate(text, from, to) {return text + ':' + to;}","text:zh"),
                ("tts","async function tts(text,lang) {return [82,73,70,70];}","UklGRg==")})
            {
                File.WriteAllText(Path.Combine(src,"info.json"),JsonSerializer.Serialize(new {
                    id="plugin.test."+kind,plugin_type=kind,display=kind,language=new {en="en"}}));
                File.WriteAllText(Path.Combine(src,"main.js"),script);
                var file=Path.Combine(temp.FullName,kind+".potext");ZipFile.CreateFromDirectory(src,file);
                var catalog=PluginCatalog.Load();
                var instance=catalog.Add(PotPackage.Install(file));catalog.Save();
                if(!PluginCatalog.Load().Services.Any(s=>s.Kind==kind && s.Enabled && s.Key==instance.Key))throw new Exception("Plugin config not preserved");
                var call=new PluginCall(instance.Package().DirectoryPath,cache,kind,kind=="recognize"?"AA==":"text","en","zh",
                    new(){["prefix"]="test-"},"Direct","");
                if(PotRuntime.Execute(call)!=expected)throw new Exception("Wrong result for "+kind);
                if(PotPackage.Install(file).DirectoryPath!=instance.Package().DirectoryPath)throw new Exception("Duplicate installation");
            }
            Console.WriteLine("PASS import, configuration roundtrip and script results for OCR, translation and speech");
            var screen=System.Windows.Forms.Screen.FromPoint(System.Windows.Forms.Cursor.Position);
            var region=screen.Bounds;
            var image=BitmapSource.Create(region.Width,region.Height,96,96,PixelFormats.Bgra32,null,
                new byte[region.Width*region.Height*4],region.Width*4);
            var capture=new CaptureWindow(region,screen,image,selectForOcr:true);
            BitmapSource? result=null;capture.Recognized+=bitmap=>result=bitmap;
            capture.Show();app.Dispatcher.Invoke(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
            var canvas=capture.SelectionCanvas;
            canvas.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice,0,MouseButton.Left){RoutedEvent=UIElement.PreviewMouseLeftButtonDownEvent});
            if(!canvas.IsMouseCaptured)throw new Exception("OCR selection did not capture the mouse");
            canvas.RaiseEvent(new MouseButtonEventArgs(Mouse.PrimaryDevice,0,MouseButton.Left){RoutedEvent=Mouse.MouseUpEvent});
            if(result==null || capture.IsVisible)throw new Exception("OCR selection must return the crop on release");
            Console.WriteLine("PASS OCR selection returns an image directly on mouse release");
            if(paddlePackage!=null)CheckOfflineWindow(paddlePackage,temp.FullName);
        }
        finally {temp.Delete(true);}
    }

    private static void CheckOfflineWindow(string file,string root)
    {
        Storage.BundleRoot=Storage.Root=Path.Combine(root,"portable");
        ZipFile.ExtractToDirectory(file,Path.Combine(Storage.Root,"plugins","bundled",PotPackage.PaddleId));
        var catalog=PluginCatalog.Load();
        if(!catalog.Services.Any(s=>s.Kind=="recognize" && s.Enabled && s.Package().Id==PotPackage.PaddleId))throw new Exception("Missing default Paddle service");
        var drawing=new DrawingVisual();
        using(var dc=drawing.RenderOpen())
        {
            dc.DrawRectangle(Brushes.White,null,new Rect(0,0,720,110));
            var label=new FormattedText("文字识别 OFFICE 2026",System.Globalization.CultureInfo.InvariantCulture,
                FlowDirection.LeftToRight,new Typeface("Microsoft YaHei"),40,Brushes.Black,1);
            dc.DrawText(label,new Point(12,15));
        }
        var sample=new RenderTargetBitmap(720,110,96,96,PixelFormats.Pbgra32);sample.Render(drawing);sample.Freeze();
        var window = new OcrWindow(() => new Settings(), catalog, _ => {});
        try
        {
            var monitor = System.Windows.Forms.Screen.FromPoint(CaptureWindow.PhysicalCursorPosition);
            WaitForOcr(window.Dispatcher.Invoke(() => window.ShowImageAsync(sample, monitor),
                System.Windows.Threading.DispatcherPriority.Normal));
            var result = window.CombinedResults();
            if(!result.Contains("2026") || !result.Contains("文字识别"))throw new Exception("Paddle result: "+result);
            Console.WriteLine("PASS first-run OCR window with bundled Paddle: "+result);
        }
        finally {window.Close();}
    }

    internal static void WaitForOcr(System.Threading.Tasks.Task task)
    {
        var loop = new System.Windows.Threading.DispatcherFrame();
        var timer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromSeconds(100) };
        timer.Tick += (_, _) => loop.Continue = false;
        task.GetAwaiter().OnCompleted(() => loop.Continue = false);
        timer.Start();
        System.Windows.Threading.Dispatcher.PushFrame(loop);
        timer.Stop();
        if (!task.IsCompleted) throw new TimeoutException("OCR did not complete");
        task.GetAwaiter().GetResult();
    }
}

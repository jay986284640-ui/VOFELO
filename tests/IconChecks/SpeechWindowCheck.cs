using System;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using VOFELO;

internal static class SpeechWindowCheck
{
    [System.Runtime.InteropServices.DllImport("winmm.dll")]
    private static extern uint waveOutGetNumDevs();

    internal static void Run()
    {
        var application=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
        application.Resources.MergedDictionaries.Add(new ResourceDictionary {Source=new Uri("/VOFELO;component/Assets/FluentIcons.xaml",UriKind.Relative)});
        application.Resources.Add("LanguageComboBox",new Style(typeof(ComboBox)));
        var playback=new SpeechPlayback();
        var translation=new TranslationWindow(new PluginCatalog(),()=>new Settings(),playback);
        var target=new Window {Title="Speech focus test",Width=320,Height=160,Topmost=true};
        var completion=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        CancellationToken speechToken=default;
        var reading=playback.RunAsync(token=>
        {
            speechToken=token;
            return completion.Task.WaitAsync(token);
        });
        try
        {
            translation.Show();
            translation.Activate();
            WaitUntil(()=>translation.IsActive,"translation window activates");
            target.Show();
            target.Activate();
            WaitUntil(()=>!translation.IsLoaded,"translation window dismisses on focus loss");
            DeveloperChecks.Equal(false,speechToken.IsCancellationRequested,"dismissal does not cancel speech");
            DeveloperChecks.Equal(false,reading.IsCompleted,"speech remains active behind the closed window");

            var reopened=new TranslationWindow(new PluginCatalog(),()=>new Settings(),playback) {Topmost=true};
            reopened.Show();
            reopened.Close();
            DeveloperChecks.Equal(true,speechToken.IsCancellationRequested,"explicit close still stops speech");
            WaitUntil(()=>reading.IsCompleted,"cancelled speech completes");

            if (waveOutGetNumDevs()==0 && Environment.GetEnvironmentVariable("RUNNER_ENVIRONMENT")=="github-hosted")
            {
                using var input=new System.IO.MemoryStream(SpeechPlayback.CreateWarmupWave());
                using var wave=new System.Media.SoundPlayer(input);
                wave.Load();
                if (!wave.IsLoadCompleted) throw new InvalidOperationException("Could not load the local WAV");
                Console.WriteLine("::warning::No audio output device. Verified WAV loading and speech ownership, skipped physical playback.");
                return;
            }
            var media=Dispatcher.CurrentDispatcher.InvokeAsync(
                ()=>SpeechPlayback.PlayAudioAsync(SpeechPlayback.CreateWarmupWave(),CancellationToken.None)).Task.Unwrap();
            WaitUntil(()=>media.IsCompleted,"local WAV playback reaches completion",TimeSpan.FromSeconds(15));
            media.GetAwaiter().GetResult();
            Console.WriteLine("PASS local WAV opens, primes the output device, and reaches MediaEnded");
        }
        finally
        {
            completion.TrySetResult();
            playback.Stop();
            target.Close();
            application.Shutdown();
        }
    }

    private static void WaitUntil(Func<bool> condition,string step,TimeSpan? timeout=null)
    {
        var clock=Stopwatch.StartNew();
        var limit=timeout??TimeSpan.FromSeconds(3);
        while(!condition())
        {
            if(clock.Elapsed>=limit) throw new TimeoutException(step);
            var frame=new DispatcherFrame();
            var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(25)};
            timer.Tick+=(_,_)=>{timer.Stop();frame.Continue=false;};
            timer.Start();
            Dispatcher.PushFrame(frame);
        }
    }
}

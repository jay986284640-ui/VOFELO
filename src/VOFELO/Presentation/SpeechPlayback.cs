using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Media;

namespace VOFELO;

internal sealed class SpeechPlayback
{
    private static readonly string? DiagnosticPath=Environment.GetEnvironmentVariable("VOFELO_SPEECH_DIAGNOSTICS");
    private CancellationTokenSource? current;

    internal async Task RunAsync(Func<CancellationToken,Task> play)
    {
        Stop();
        using var session=new CancellationTokenSource();
        current=session;
        Log("speech requested");
        try
        {
            await play(session.Token);
        }
        finally
        {
            if(ReferenceEquals(current,session))current=null;
        }
    }

    internal void Stop()
    {
        if(current is not {IsCancellationRequested:false} active)return;
        Log("speech cancelled");
        active.Cancel();
    }

    internal static async Task PlayAudioAsync(byte[] bytes,CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        if(bytes.Length==0)throw new InvalidDataException(UiText.Get("语音插件没有返回音频。"));

        string extension=bytes.AsSpan().StartsWith("RIFF"u8)?".wav":".mp3";
        string path=Path.Combine(Path.GetTempPath(),"vofelo-speech-"+Guid.NewGuid()+extension);
        string warmupPath=Path.ChangeExtension(path,".warmup.wav");
        var player=new MediaPlayer();
        var warmup=new MediaPlayer {Volume=1};
        var opened=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var ended=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var elapsed=new Stopwatch();
        player.MediaOpened+=(_,_)=>opened.TrySetResult();
        player.MediaEnded+=(_,_)=>ended.TrySetResult();
        player.MediaFailed+=(_,e)=>
        {
            Log($"media failed with {e.ErrorException.GetType().Name} 0x{e.ErrorException.HResult:X}");
            if(!opened.TrySetException(e.ErrorException))ended.TrySetException(e.ErrorException);
        };
        var warmupOpened=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        warmup.MediaOpened+=(_,_)=>warmupOpened.TrySetResult(true);
        warmup.MediaFailed+=(_,_)=>warmupOpened.TrySetResult(false);

        // Playback and cancellation are owned by the application's UI thread.
        void Cleanup()
        {
            player.Close();
            warmup.Close();
            DeleteTemporaryAudio(path);
            DeleteTemporaryAudio(warmupPath);
        }

        try
        {
            await File.WriteAllBytesAsync(path,bytes,token);
            using var stop=token.Register(Cleanup);
            token.ThrowIfCancellationRequested();
            player.Open(new Uri(path));
            await opened.Task.WaitAsync(TimeSpan.FromSeconds(10),token);
            Log($"audio opened: {bytes.Length} bytes, {extension}, duration {(player.NaturalDuration.HasTimeSpan ? player.NaturalDuration.TimeSpan.ToString() : "unknown")}");

            // Give an idle audio endpoint time to wake before the first syllable.
            await File.WriteAllBytesAsync(warmupPath,CreateWarmupWave(),token);
            warmup.Open(new Uri(warmupPath));
            try
            {
                if(await warmupOpened.Task.WaitAsync(TimeSpan.FromSeconds(2),token))
                {
                    warmup.Play();
                    await Task.Delay(300,token);
                }
            }
            catch(TimeoutException) { Log("audio warmup timed out"); }

            token.ThrowIfCancellationRequested();
            Log("audio playback started");
            elapsed.Start();
            player.Play();
            await ended.Task.WaitAsync(token);
            Log($"audio reached end: position {player.Position}, wall time {elapsed.Elapsed}");
        }
        finally
        {
            Cleanup();
        }
    }

    internal static byte[] CreateWarmupWave()
    {
        const int sampleRate=48000;
        const int samples=sampleRate;
        const short bytesPerSample=2;
        const int dataLength=samples*bytesPerSample;
        using var output=new MemoryStream(44+dataLength);
        using var writer=new BinaryWriter(output);
        writer.Write("RIFF"u8);
        writer.Write(36+dataLength);
        writer.Write("WAVEfmt "u8);
        writer.Write(16);
        writer.Write((short)1);
        writer.Write((short)1);
        writer.Write(sampleRate);
        writer.Write(sampleRate*bytesPerSample);
        writer.Write(bytesPerSample);
        writer.Write((short)(bytesPerSample*8));
        writer.Write("data"u8);
        writer.Write(dataLength);
        // A very low signal prevents the endpoint treating the entire buffer as digital silence.
        for(int i=0;i<samples;i++)writer.Write((short)(i%192<96?2:-2));
        return output.ToArray();
    }

    private static void DeleteTemporaryAudio(string path)
    {
        try { File.Delete(path); }
        catch(IOException) { }
        catch(UnauthorizedAccessException) { }
    }

    private static void Log(string message)
    {
        if(string.IsNullOrWhiteSpace(DiagnosticPath))return;
        try { File.AppendAllText(DiagnosticPath,$"{DateTimeOffset.Now:O} {message}{Environment.NewLine}"); }
        catch(IOException) { }
        catch(UnauthorizedAccessException) { }
    }
}

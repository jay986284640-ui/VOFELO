using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Security.Authentication;

namespace VOFELO;

// Runs inside HttpClient's timeout, so all attempts share one cancellation budget.
internal sealed class TlsRetryHandler(HttpMessageHandler transport) : DelegatingHandler(transport)
{
    private const int MaxRetries = 2;

    protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
    {
        var originalUri = request.RequestUri;
        var started = Stopwatch.GetTimestamp();
        for (int attempt = 1; ; attempt++)
        {
            cancellationToken.ThrowIfCancellationRequested();
            try
            {
                return await base.SendAsync(request, cancellationToken).ConfigureAwait(false);
            }
            catch (HttpRequestException error)
            {
                // A redirect can fail its own handshake after the original POST was sent.
                bool retry = attempt <= MaxRetries && ReferenceEquals(request.RequestUri, originalUri)
                    && IsHandshakeDisconnect(error);
                Trace.TraceWarning("HTTP {0} attempt={1} elapsedMs={2:F0} retry={3}",
                    error.HttpRequestError, attempt, Stopwatch.GetElapsedTime(started).TotalMilliseconds, retry);
                if (!retry) throw;

                // No HTTP bytes were sent on the failed TLS connection. Re-enter only
                // the transport, keeping the original headers, body and proxy settings.
                await Task.Delay(250 * attempt + Random.Shared.Next(100), cancellationToken).ConfigureAwait(false);
            }
        }
    }

    private static bool IsHandshakeDisconnect(HttpRequestException error)
    {
        if (error.HttpRequestError != HttpRequestError.SecureConnectionError) return false;
        for (Exception? cause = error.InnerException; cause != null; cause = cause.InnerException)
            if (cause is AuthenticationException) return false;
        return error.InnerException is IOException;
    }
}

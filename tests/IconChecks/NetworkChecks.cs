using System;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Authentication;
using System.Threading;
using System.Threading.Tasks;
using VOFELO;
using static DeveloperChecks;

internal static class NetworkChecks
{
    private sealed class Transport(Func<HttpRequestMessage, int, HttpStatusCode> send) : HttpMessageHandler
    {
        internal int Attempts { get; private set; }

        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token) =>
            Task.FromResult(new HttpResponseMessage(send(request, ++Attempts)));
    }

    private static HttpRequestException Disconnect() =>
        new(HttpRequestError.SecureConnectionError, "TLS", new IOException("EOF"));

    internal static async Task Run()
    {
        const string url = "https://service.invalid/";
        var transport = new Transport((_, attempt) => attempt == 1 ? throw Disconnect() : HttpStatusCode.OK);
        using (var client = new HttpClient(new TlsRetryHandler(transport)))
        using (var response = await client.PostAsync(url, new StringContent("test")))
        {
            Equal(HttpStatusCode.OK, response.StatusCode, "TLS handshake recovers");
            Equal(2, transport.Attempts, "Stop after first successful handshake");
        }

        foreach (var status in new[] { HttpStatusCode.Unauthorized, HttpStatusCode.Forbidden, HttpStatusCode.TooManyRequests })
        {
            var server = new Transport((_, _) => status);
            using var client = new HttpClient(new TlsRetryHandler(server));
            using var response = await client.GetAsync(url);
            Equal(status, response.StatusCode, "Return HTTP status to plugin");
            Equal(1, server.Attempts, "No retry on HTTP response");
        }

        using var cancel = new CancellationTokenSource();
        var interrupted = new Transport((_, _) => { cancel.Cancel(); throw Disconnect(); });
        using (var client = new HttpClient(new TlsRetryHandler(interrupted)))
        {
            try
            {
                using var response = await client.GetAsync(url, cancel.Token);
                throw new InvalidOperationException("Cancellation ignored");
            }
            catch (OperationCanceledException) when (cancel.IsCancellationRequested) { }
            Equal(1, interrupted.Attempts, "Cancellation prevents retry");
        }

        await CheckFailure(Disconnect(), 3, "Bound consecutive handshake failures");
        await CheckFailure(new HttpRequestException(HttpRequestError.SecureConnectionError, "TLS",
            new AuthenticationException("certificate")), 1, "Never retry certificate rejection");
        await CheckFailure(new HttpRequestException(HttpRequestError.ResponseEnded, "EOF",
            new IOException()), 1, "Never replay POST after response EOF");
        await CheckFailure(Disconnect(), 1, "Never replay POST after redirect", redirect: true);

        static async Task CheckFailure(HttpRequestException failure, int attempts, string label, bool redirect = false)
        {
            var server = new Transport((request, _) =>
            {
                if (redirect) request.RequestUri = new Uri("https://redirect.invalid/");
                throw failure;
            });
            using var client = new HttpClient(new TlsRetryHandler(server));
            try
            {
                using var response = await client.PostAsync(url, new StringContent("test"));
                throw new InvalidOperationException("Expected transport failure");
            }
            catch (HttpRequestException error) when (ReferenceEquals(error, failure)) { }
            Equal(attempts, server.Attempts, label);
        }
    }
}

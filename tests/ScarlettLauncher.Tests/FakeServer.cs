using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;

namespace ScarlettLauncher.Tests;

/// <summary>A server that answers what each test says, and keeps what it was sent.</summary>
internal sealed class FakeServer : IAsyncDisposable
{
    private readonly HttpListener _listener = new();
    private readonly Task _loop;

    public FakeServer(Func<string, (int Status, string Json)> reply, List<string> posts, int port = 0)
    {
        var probe = new TcpListener(IPAddress.Loopback, port);
        probe.Start();
        Address = $"127.0.0.1:{((IPEndPoint)probe.LocalEndpoint).Port}";
        probe.Stop();
        _listener.Prefixes.Add($"http://{Address}/");
        _listener.Start();
        _loop = Task.Run(async () =>
        {
            while (true)
            {
                HttpListenerContext ctx;
                try { ctx = await _listener.GetContextAsync(); }
                catch (Exception ex) when (ex is HttpListenerException or ObjectDisposedException || !_listener.IsListening) { return; }  // it was closed, maybe while it started
                if (ctx.Request.HttpMethod == "POST")
                {
                    using var reader = new StreamReader(ctx.Request.InputStream);
                    posts.Add(await reader.ReadToEndAsync());
                }
                (int status, string json) = reply(ctx.Request.Url!.AbsolutePath);
                ctx.Response.StatusCode = status;
                await ctx.Response.OutputStream.WriteAsync(Encoding.UTF8.GetBytes(json));
                ctx.Response.Close();
            }
        });
    }

    public string Address { get; }

    public async ValueTask DisposeAsync()
    {
        _listener.Close();
        await _loop;
    }
}

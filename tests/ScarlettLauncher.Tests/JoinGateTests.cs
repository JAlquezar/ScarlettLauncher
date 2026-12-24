using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class JoinGateTests
{
    [Fact]
    public void ASecondEntry_WaitsForTheFirstOne()
    {
        var gate = new JoinGate();
        Assert.True(gate.TryEnter("a:27020", launchAfter: false));
        Assert.False(gate.TryEnter("a:27020", launchAfter: false));
        Assert.False(gate.LaunchAfter);
        Assert.False(gate.TryEnter("b:27020", launchAfter: true));
        Assert.False(gate.LaunchAfter);  // it was for another server
        Assert.False(gate.TryEnter("A:27020 ", launchAfter: true));
        Assert.False(gate.TryEnter("a:27020", launchAfter: false));
        Assert.True(gate.LaunchAfter);  // what was asked for meanwhile is done at the end
        gate.Leave();
        Assert.True(gate.TryEnter("b:27020", launchAfter: false));
        Assert.False(gate.LaunchAfter);
    }
}

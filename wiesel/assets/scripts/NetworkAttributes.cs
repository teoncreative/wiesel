using System;

namespace WieselEngine
{
    /// <summary>Marks a method a client can invoke on the server's copy of an entity.</summary>
    /// <remarks>
    /// Delivery policy belongs on the call, not the call site, so it lives here.
    /// The default is reliable and ordered on the RPC channel, which is right for
    /// anything that happens once and must not be lost. It is wrong for state
    /// sent every tick: a reliable stream stalls behind a retransmit, and by the
    /// time a dropped input arrives a newer one has replaced it. Send that kind
    /// unreliable on a channel of its own.
    /// </remarks>
    [AttributeUsage(AttributeTargets.Method)]
    public class ServerRpcAttribute : Attribute
    {
        /// <summary>Channel to send on. 0 to 3 are the engine's; game traffic starts at 4.</summary>
        public int Channel { get; set; } = NetworkChannel.Rpc;

        /// <summary>Retransmit until acknowledged.</summary>
        public bool Reliable { get; set; } = true;

        /// <summary>Without Reliable this means sequenced: anything older than what already arrived is dropped rather than delivered late.</summary>
        public bool Ordered { get; set; } = true;
    }

    /// <summary>Marks a method the server can invoke on every client's copy of an entity.</summary>
    /// <remarks>See <see cref="ServerRpcAttribute"/> for what the delivery policy means.</remarks>
    [AttributeUsage(AttributeTargets.Method)]
    public class ClientRpcAttribute : Attribute
    {
        public int Channel { get; set; } = NetworkChannel.Rpc;
        public bool Reliable { get; set; } = true;
        public bool Ordered { get; set; } = true;
    }

    /// <summary>The channels the engine reserves, mirroring w_network.h.</summary>
    public static class NetworkChannel
    {
        public const int Control = 0;
        public const int State = 1;
        public const int Rpc = 2;
        public const int SyncVar = 3;

        /// <summary>First channel a game may use. Anything below is the engine's.</summary>
        public const int Game = 4;
    }
}

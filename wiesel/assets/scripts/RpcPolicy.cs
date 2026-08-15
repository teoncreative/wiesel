using System;
using System.Collections.Generic;
using System.Reflection;

namespace WieselEngine
{
    /// <summary>
    /// The delivery policy declared on an [ServerRpc] or [ClientRpc] method.
    /// </summary>
    /// <remarks>
    /// Resolved by reflection once per method and then cached. An RPC sent every
    /// tick would otherwise pay for an attribute lookup every tick, which is the
    /// exact case the policy exists to make cheap.
    /// </remarks>
    public struct RpcPolicy
    {
        public int Channel;
        public bool Reliable;
        public bool Ordered;

        static readonly Dictionary<string, RpcPolicy> cache =
            new Dictionary<string, RpcPolicy>();

        public static RpcPolicy For(Type owner, string methodName, bool toServer)
        {
            string key = owner.FullName + "|" + methodName + "|" + toServer;
            RpcPolicy policy;
            if (cache.TryGetValue(key, out policy))
            {
                return policy;
            }

            // Default to the engine's RPC channel, reliable and ordered, which
            // is what an RPC without an attribute or with a bare one gets.
            policy.Channel = NetworkChannel.Rpc;
            policy.Reliable = true;
            policy.Ordered = true;

            MethodInfo method = owner.GetMethod(
                methodName,
                BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
            if (method != null)
            {
                if (toServer)
                {
                    var attribute = (ServerRpcAttribute)Attribute.GetCustomAttribute(
                        method, typeof(ServerRpcAttribute));
                    if (attribute != null)
                    {
                        policy.Channel = attribute.Channel;
                        policy.Reliable = attribute.Reliable;
                        policy.Ordered = attribute.Ordered;
                    }
                }
                else
                {
                    var attribute = (ClientRpcAttribute)Attribute.GetCustomAttribute(
                        method, typeof(ClientRpcAttribute));
                    if (attribute != null)
                    {
                        policy.Channel = attribute.Channel;
                        policy.Reliable = attribute.Reliable;
                        policy.Ordered = attribute.Ordered;
                    }
                }
            }

            cache[key] = policy;
            return policy;
        }
    }
}

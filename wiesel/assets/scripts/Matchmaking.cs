using System;
using System.Collections.Generic;
using System.Globalization;

namespace WieselEngine
{
    /// <summary>
    /// Finds other players through a zmustr service and connects the game to
    /// them directly.
    /// </summary>
    /// <remarks>
    /// Connect once, for example from the main menu. Requests return at once;
    /// what comes of them arrives in <see cref="MonoBehavior.OnMatchmaking"/>,
    /// and the properties here always hold the current state.
    ///
    /// The players of a match talk to each other without the service, so a match
    /// goes on while it is away. A lost player is connected again by itself when
    /// possible.
    /// </remarks>
    public static class Matchmaking
    {
        /// <summary>
        /// Goes online, and stays so: a lost connection is made again.
        /// </summary>
        /// <param name="region">Picks the relay, by the names the relays have.</param>
        /// <param name="relayOnly">Never tells other players this machine's
        /// address. Needs a relay and costs latency.</param>
        /// <remarks>
        /// Only players with the same game version meet. This machine's player is
        /// kept in <c>user://</c>. A second copy of the game is the same player and
        /// takes over; start it with <c>--game-data</c> and another folder to test
        /// alone. The editor is a player of its own.
        /// </remarks>
        /// <returns>False when the project has no server, see Online in Project
        /// Settings. The editor also exports the server from there.</returns>
        public static bool Connect(string region = "", bool relayOnly = false)
        {
            return Internals.Matchmaking_ConnectProject(region, relayOnly);
        }

        /// <summary>The same with another server than the project's.</summary>
        /// <param name="endpoint">Address of the server, like https://mm.irrl.dev</param>
        /// <param name="game">The game's id there.</param>
        public static void ConnectTo(string endpoint, string game, string region = "", bool relayOnly = false)
        {
            Internals.Matchmaking_Connect(endpoint, game, region, relayOnly);
        }

        /// <summary>Goes offline and leaves the match.</summary>
        public static void Disconnect()
        {
            Internals.Matchmaking_Disconnect();
        }

        /// <summary>Whether the service is there right now.</summary>
        public static bool IsOnline
        {
            get { return Internals.Matchmaking_IsOnline(); }
        }

        /// <summary>This player's id. Empty before the first time online.</summary>
        public static string Player
        {
            get { return Internals.Matchmaking_GetPlayer(); }
        }

        // -- Searching --

        /// <summary>Searches a match, for the whole lobby when its owner asks.</summary>
        /// <param name="queue">One of the queues in the game's file at the service.</param>
        /// <param name="attributes">What has to fit, like a map. The queue says how.</param>
        /// <param name="data">Up to 2 KB that every player of the match gets to
        /// see, like a hero or a name.</param>
        public static void Find(string queue, MatchAttributes attributes = null, string data = "")
        {
            Internals.Matchmaking_Find(queue, MatchAttributes.Pack(attributes), data);
        }

        public static void CancelSearch()
        {
            Internals.Matchmaking_CancelSearch();
        }

        public static bool IsSearching
        {
            get { return Internals.Matchmaking_IsSearching(); }
        }

        // -- Lobbies --

        /// <param name="attributes">Seen by everybody inside, set by the owner.</param>
        /// <param name="data">This player's own, like for <see cref="Find"/>.</param>
        /// <param name="maxPlayers">0 for as many as the game allows.</param>
        public static void CreateLobby(MatchAttributes attributes = null, string data = "", int maxPlayers = 0)
        {
            Internals.Matchmaking_CreateLobby(MatchAttributes.Pack(attributes), data, maxPlayers);
        }

        public static void JoinLobby(string code, string data = "")
        {
            Internals.Matchmaking_JoinLobby(code, data);
        }

        public static void LeaveLobby()
        {
            Internals.Matchmaking_LeaveLobby();
        }

        /// <summary>Owner only.</summary>
        public static void SetLobbyAttributes(MatchAttributes attributes)
        {
            Internals.Matchmaking_SetLobby(MatchAttributes.Pack(attributes));
        }

        /// <summary>Changes this player's data in the lobby.</summary>
        public static void SetLobbyData(string data)
        {
            Internals.Matchmaking_SetData(data);
        }

        /// <summary>Owner only.</summary>
        public static void Kick(string player)
        {
            Internals.Matchmaking_Kick(player);
        }

        /// <summary>Owner only. Starts a match with whoever is in the lobby.</summary>
        public static void StartLobby()
        {
            Internals.Matchmaking_StartLobby();
        }

        /// <summary>The lobby this player is in, or null.</summary>
        public static Lobby Lobby
        {
            get
            {
                Refresh();
                return lobby;
            }
        }

        // -- The match --

        /// <summary>
        /// The match this player is in, or null. Stays until <see cref="LeaveMatch"/>
        /// or the next search, also after it ended.
        /// </summary>
        public static Match Match
        {
            get
            {
                Refresh();
                return match;
            }
        }

        /// <summary>Host only. Ends the match for the service.</summary>
        /// <remarks>
        /// The players stay connected until they leave, so there is time for a
        /// result screen.
        /// </remarks>
        public static void FinishMatch(MatchAttributes result = null)
        {
            Internals.Matchmaking_FinishMatch(MatchAttributes.Pack(result));
        }

        /// <summary>
        /// Leaves for good and closes the connections. What was sent right before
        /// may not arrive.
        /// </summary>
        public static void LeaveMatch()
        {
            Internals.Matchmaking_LeaveMatch();
        }

        /// <summary>Whether there is a connection to that player right now.</summary>
        public static bool IsConnected(string player)
        {
            return Internals.Matchmaking_IsConnected(player);
        }

        /// <summary>The most bytes one message can have.</summary>
        public const int MaxMessage = 32 * 1024;

        /// <summary>Sends bytes to another player of the match.</summary>
        /// <param name="reliable">Sent again until it arrives.</param>
        /// <param name="ordered">Arrives after everything sent before it on the
        /// channel. Without <paramref name="reliable"/> whatever is late is
        /// dropped.</param>
        /// <param name="channel">0 to 255. Channels do not wait for each other.</param>
        /// <returns>False when not even a reliable message was taken: no connection,
        /// too big, or too much is waiting already.</returns>
        public static bool Send(string player, byte[] data, bool reliable = true, bool ordered = true, int channel = 0)
        {
            return Internals.Matchmaking_Send(player, data, reliable, ordered, channel);
        }

        /// <summary>
        /// Sends to everybody this player is connected to. In a star that is only
        /// the host, or everybody for the host itself. False when one of them could
        /// not be sent to.
        /// </summary>
        public static bool Broadcast(byte[] data, bool reliable = true, bool ordered = true, int channel = 0)
        {
            return Internals.Matchmaking_Broadcast(data, reliable, ordered, channel);
        }

        /// <summary>Takes the next message that arrived.</summary>
        /// <remarks>
        /// Messages wait until something takes them, so call it in a loop, in one
        /// place, every frame:
        /// <code>
        /// while (Matchmaking.Receive(out string player, out byte[] data)) { ... }
        /// </code>
        /// </remarks>
        public static bool Receive(out string player, out byte[] data)
        {
            data = Internals.Matchmaking_Receive();
            player = data != null ? Internals.Matchmaking_GetSender() : null;
            return data != null;
        }

        // Lobby and match are copied out of the engine only when they changed.
        private static int version = -1;
        private static Lobby lobby;
        private static Match match;

        private static void Refresh()
        {
            int current = Internals.Matchmaking_GetVersion();
            if (current == version)
            {
                return;
            }
            version = current;
            string[] packed = Internals.Matchmaking_GetLobby();
            lobby = packed != null ? new Lobby(new PackedReader(packed)) : null;
            packed = Internals.Matchmaking_GetMatch();
            match = packed != null ? new Match(new PackedReader(packed)) : null;
        }
    }

    /// <summary>Named values: numbers, texts and booleans.</summary>
    /// <example><code>new MatchAttributes { ["map"] = 2, ["hard"] = true }</code></example>
    public class MatchAttributes : Dictionary<string, object>
    {
        public double Number(string name, double fallback = 0)
        {
            return TryGetValue(name, out object value) && value is double ? (double)value : fallback;
        }

        public string Text(string name, string fallback = "")
        {
            return TryGetValue(name, out object value) && value is string ? (string)value : fallback;
        }

        public bool Flag(string name, bool fallback = false)
        {
            return TryGetValue(name, out object value) && value is bool ? (bool)value : fallback;
        }

        // Name, type and value of each, one after the other.
        internal static string[] Pack(MatchAttributes attributes)
        {
            List<string> packed = new List<string>();
            if (attributes != null)
            {
                foreach (KeyValuePair<string, object> item in attributes)
                {
                    packed.Add(item.Key);
                    if (item.Value is bool)
                    {
                        packed.Add("b");
                        packed.Add((bool)item.Value ? "1" : "0");
                    }
                    else if (item.Value is string)
                    {
                        packed.Add("s");
                        packed.Add((string)item.Value);
                    }
                    else
                    {
                        // throws for anything that is not a number
                        double number = Convert.ToDouble(item.Value, CultureInfo.InvariantCulture);
                        packed.Add("n");
                        packed.Add(number.ToString("R", CultureInfo.InvariantCulture));
                    }
                }
            }
            return packed.ToArray();
        }
    }

    public class MatchPlayer
    {
        public string Id { get; internal set; }

        /// <summary>0 without teams.</summary>
        public int Team { get; internal set; }

        /// <summary>What the player sent along when searching.</summary>
        public string Data { get; internal set; }

        public bool IsLocal
        {
            get { return Id == Matchmaking.Player; }
        }
    }

    public class Match
    {
        public string Id { get; }

        /// <summary>Empty for a match out of a lobby.</summary>
        public string Queue { get; }

        /// <summary>Id of the player who decides when somebody has to.</summary>
        public string Host { get; }

        /// <summary>The same number for everybody, for a shared random generator.</summary>
        public int Seed { get; }

        /// <summary>In the same order for everybody.</summary>
        public IReadOnlyList<MatchPlayer> Players { get; }

        public MatchAttributes Attributes { get; }

        /// <summary>The service is done with it. The players may still be connected.</summary>
        public bool IsOver { get; }

        public bool IsHost
        {
            get { return Host == Matchmaking.Player; }
        }

        internal Match(PackedReader reader)
        {
            Id = reader.Text();
            Queue = reader.Text();
            Host = reader.Text();
            Seed = reader.Int();
            IsOver = reader.Flag();
            Players = reader.Players();
            Attributes = reader.Attributes();
        }
    }

    public class Lobby
    {
        /// <summary>What others type to join.</summary>
        public string Code { get; }
        public string Owner { get; }
        public int MaxPlayers { get; }

        /// <summary>Whether the owner searches a match for everybody.</summary>
        public bool IsSearching { get; }
        public IReadOnlyList<MatchPlayer> Members { get; }
        public MatchAttributes Attributes { get; }

        public bool IsOwner
        {
            get { return Owner == Matchmaking.Player; }
        }

        internal Lobby(PackedReader reader)
        {
            Code = reader.Text();
            Owner = reader.Text();
            MaxPlayers = reader.Int();
            IsSearching = reader.Flag();
            Members = reader.Players();
            Attributes = reader.Attributes();
        }
    }

    // Order as in MatchmakingEvent::Type.
    public enum MatchmakingEventType
    {
        /// <summary>Connected to the service.</summary>
        Online = 0,
        /// <summary>The service is gone, see Reason. Final when it is not tried again.</summary>
        Offline = 1,
        Searching = 2,
        /// <summary>Without a match, see Reason.</summary>
        SearchEnded = 3,
        /// <summary>
        /// There is a match. The other players are being connected. Resumed when
        /// this player was in it before the game was started again.
        /// </summary>
        MatchFound = 4,
        /// <summary>
        /// See Reason. After <c>connection_failed</c> everybody searches again by
        /// itself.
        /// </summary>
        MatchEnded = 6,
        /// <summary>The lobby changed.</summary>
        LobbyChanged = 7,
        LobbyEnded = 8,
        /// <summary>A request was refused, see Request and Reason.</summary>
        Refused = 9,
        PeerConnected = 10,
        /// <summary>
        /// The player left, or the connection broke and is being repaired. Messages
        /// may be missing after it, so start over with them on PeerConnected.
        /// </summary>
        PeerLost = 11,
        /// <summary>Connected to everybody for the first time.</summary>
        MatchReady = 12,
    }

    public class MatchmakingEvent
    {
        public MatchmakingEventType Type { get; internal set; }

        /// <summary>Id of the other player, for PeerConnected and PeerLost.</summary>
        public string Player { get; internal set; }

        /// <summary>One word from the service, like <c>not_owner</c>.</summary>
        public string Reason { get; internal set; }

        /// <summary>What was refused, like <c>find</c>.</summary>
        public string Request { get; internal set; }

        public bool Final { get; internal set; }
        public bool Resumed { get; internal set; }

        /// <summary>For PeerConnected: not directly, but through a relay.</summary>
        public bool Relayed { get; internal set; }
    }

    // Reads what the engine packs into texts, in the same order.
    internal class PackedReader
    {
        private readonly string[] packed;
        private int next;

        public PackedReader(string[] packed)
        {
            this.packed = packed;
        }

        public string Text()
        {
            return packed[next++];
        }

        public int Int()
        {
            return int.Parse(Text(), CultureInfo.InvariantCulture);
        }

        public bool Flag()
        {
            return Text() == "1";
        }

        public List<MatchPlayer> Players()
        {
            int count = Int();
            List<MatchPlayer> players = new List<MatchPlayer>(count);
            for (int i = 0; i < count; i++)
            {
                players.Add(new MatchPlayer { Id = Text(), Team = Int(), Data = Text() });
            }
            return players;
        }

        // Everything that is left.
        public MatchAttributes Attributes()
        {
            MatchAttributes attributes = new MatchAttributes();
            while (next < packed.Length)
            {
                string name = Text();
                string type = Text();
                string value = Text();
                if (type == "b")
                {
                    attributes[name] = value == "1";
                }
                else if (type == "n")
                {
                    attributes[name] = double.Parse(value, CultureInfo.InvariantCulture);
                }
                else
                {
                    attributes[name] = value;
                }
            }
            return attributes;
        }
    }
}

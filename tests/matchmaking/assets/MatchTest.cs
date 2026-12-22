using System;
using System.Collections.Generic;
using System.Text;
using WieselEngine;

// Two copies of this play one round of everything Matchmaking has. The result
// ends up in user://result.txt, "ok" or what went wrong. See matchmaking.sh.
public class MatchTest : MonoBehavior
{
    private const int MessageCount = 200;

    private readonly List<string> seen = new List<string>();
    private bool relayOnly;
    private bool rematch;
    private int received;
    private bool inLobby;
    private bool started;
    private bool done;

    public override void OnStart()
    {
        Check(Matchmaking.Match == null && Matchmaking.Lobby == null, "starts empty");
        Check(!Matchmaking.Connect(), "has no server of its own");
        string[] options = Files.ReadText("user://endpoint.txt").Trim().Split(' ');
        relayOnly = options.Length > 1;
        Matchmaking.ConnectTo(options[0], "wiesel", "", relayOnly);
        Matchmaking.JoinLobby("too early");
    }

    public override void OnMatchmaking(MatchmakingEvent e)
    {
        seen.Add(e.Type.ToString());
        Debug.Log("event " + e.Type + " " + e.Player + e.Request + " " + e.Reason);
        switch (e.Type)
        {
            case MatchmakingEventType.Refused:
                Check(e.Request == "join_lobby", "only the lobbies are refused, not " + e.Request);
                Check(e.Reason == (Matchmaking.IsOnline ? "no_such_lobby" : "offline"), "refused with " + e.Reason);
                break;
            case MatchmakingEventType.Online:
                Check(Matchmaking.IsOnline && Matchmaking.Player.Length > 10, "has an id");
                Matchmaking.JoinLobby("NOPE");
                Matchmaking.Find("duo", new MatchAttributes { ["map"] = 7, ["hard"] = true, ["mode"] = "\u00fcber" }, "caf\u00e9 " + Matchmaking.Player);
                break;
            case MatchmakingEventType.MatchFound:
                rematch = started;
                break;
            case MatchmakingEventType.MatchEnded:
                Check(e.Reason != "connection_failed", relayOnly ? "reaches the other one through the relay" : "reaches the other one");
                break;
            case MatchmakingEventType.PeerLost:
                Check(!rematch, "stays connected in the second match");
                break;
            case MatchmakingEventType.PeerConnected:
                Check(e.Relayed || !relayOnly, "goes through the relay");
                break;
            case MatchmakingEventType.MatchReady:
                if (!started)
                {
                    OnFirstMatch();
                }
                else
                {
                    OnLobbyMatch();
                }
                break;
            case MatchmakingEventType.LobbyChanged:
                OnLobby();
                break;
            case MatchmakingEventType.Offline:
                Check(false, "offline: " + e.Reason);
                break;
        }
    }

    private void OnFirstMatch()
    {
        started = true;
        Match match = Matchmaking.Match;
        Check(match != null && match.Queue == "duo" && match.Id.Length > 0, "knows the match");
        Check(ReferenceEquals(match, Matchmaking.Match), "is not copied every time");
        Check(match.Players.Count == 2 && match.Seed >= 0 && !match.IsOver, "has two players");
        Check(match.Attributes.Number("map") == 7 && match.Attributes.Flag("hard") && match.Attributes.Text("mode") == "\u00fcber", "keeps the attributes");
        int local = 0;
        foreach (MatchPlayer player in match.Players)
        {
            Check(player.Data == "caf\u00e9 " + player.Id, "keeps the players' data");
            local += player.IsLocal ? 1 : 0;
            Check(player.IsLocal || Matchmaking.IsConnected(player.Id), "is connected");
        }
        Check(local == 1 && !Matchmaking.IsSearching, "is one of them");
        for (int i = 0; i < MessageCount; i++)
        {
            Check(Matchmaking.Broadcast(BitConverter.GetBytes(i)), "sends");
        }
        Check(!Matchmaking.Broadcast(new byte[Matchmaking.MaxMessage + 1]), "refuses what is too big");
        Check(!Matchmaking.Send("nobody", new byte[1]), "refuses strangers");
    }

    public override void OnUpdate(float deltaTime)
    {
        while (Matchmaking.Receive(out string player, out byte[] data))
        {
            Check(Matchmaking.IsConnected(player), "knows who sent it");
            if (rematch)
            {
                Finish("ok");
                continue;
            }
            if (received < MessageCount)
            {
                Check(data.Length == 4 && BitConverter.ToInt32(data, 0) == received, "receives in order");
                received++;
                if (received == MessageCount && Matchmaking.Match.IsHost)
                {
                    Matchmaking.FinishMatch(new MatchAttributes { ["waves"] = 12 });
                    Matchmaking.CreateLobby(new MatchAttributes { ["map"] = 1 }, "host", 2);
                }
            }
            else
            {
                // the match is over, and they still talk
                Matchmaking.JoinLobby(Encoding.UTF8.GetString(data), "guest");
            }
        }
    }

    private void OnLobby()
    {
        Lobby lobby = Matchmaking.Lobby;
        Check(lobby.MaxPlayers == 2 && lobby.Attributes.Number("map") >= 1, "knows the lobby");
        if (!inLobby)
        {
            inLobby = true;
            if (lobby.IsOwner)
            {
                Check(lobby.Members.Count == 1 && lobby.Members[0].Data == "host", "is alone in it");
                Matchmaking.Broadcast(Encoding.UTF8.GetBytes(lobby.Code));
            }
        }
        else if (lobby.IsOwner && lobby.Members.Count == 2 && lobby.Attributes.Number("map") == 1)
        {
            Check(lobby.Members[1].Data == "guest", "sees the other one");
            Matchmaking.SetLobbyAttributes(new MatchAttributes { ["map"] = 2.5 });
            Matchmaking.StartLobby();
        }
    }

    private void OnLobbyMatch()
    {
        Match match = Matchmaking.Match;
        Check(match.Queue == "" && match.Attributes.Number("map") == 2.5, "starts out of the lobby");
        Check(seen.Contains("MatchEnded") && seen.Contains("Searching") && seen.Contains("PeerConnected"), "saw it all");
        Check(Matchmaking.Broadcast(new byte[1]), "sends in the second match");
    }

    private void Check(bool fine, string what)
    {
        if (!fine)
        {
            Finish("failed: " + what + ", after " + string.Join(" ", seen));
        }
    }

    private void Finish(string result)
    {
        if (!done)
        {
            done = true;
            Files.WriteText("user://result.txt", result);
        }
    }
}

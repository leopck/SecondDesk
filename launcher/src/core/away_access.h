#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::core {

// The parts of `tailscale status --json --peers=false` that the window shows.
struct TailscaleStatus {
    std::string backendState;  // NoState, NeedsLogin, NeedsMachineAuth, Stopped, Starting, Running
    std::string deviceName;    // Full name without the final dot; empty when names are off
    std::string ipv4;
    bool online = false;       // The home server answers this PC
};

// Returns false when the text is not the JSON object Tailscale prints.
bool parseTailscaleStatus(std::string_view json, TailscaleStatus& out);

enum class AwayState {
    Checking,
    NotInstalled,
    NotAnswering,   // Installed, but its Windows service does not reply
    SignedOut,
    WaitingForApproval,
    TurnedOff,
    Starting,
    ServerOffline,  // Joined, but the home server does not answer
    HostOff,        // Joined, but this PC does not accept connections
    Ready,
};

struct AwaySummary {
    AwayState state = AwayState::Checking;
    std::string title;
    std::string hint;
    std::string address;  // What to type on the phone; empty unless joined
    bool canJoin = false;
};

// status is null when Tailscale did not answer.
AwaySummary summarizeAwayAccess(bool installed, const TailscaleStatus* status, bool hostReady);

// Accepts "desk.example.com" or "https://desk.example.com/" and returns the
// https address. Plain http is refused because the key would travel unprotected.
bool normalizeServerAddress(std::string_view input, std::string& address, std::string& error);

bool validateJoinKey(std::string_view input, std::string& key, std::string& error);

// The key is read from a file so that it never appears in a command line.
std::vector<std::string> buildTailscaleJoinArgs(std::string_view serverAddress, std::string_view keyFile);

// Turns Tailscale's message into one plain sentence.
std::string plainJoinError(std::string_view output, bool timedOut);

}  // namespace seconddesk::core

#pragma once

// Keeps test programs off live control servers.
//
// dashboard/CMakeLists.txt builds every test program with no_live_control.cpp. Before main(),
// whatever the shell says:
//   - CA_CONTROL_URL names a loopback port this process bound and never listens on, so a
//     client that resolves its server from the environment is refused at once. A runner that
//     started a server for its test names it in CA_TEST_CONTROL_URL, which is used instead
//     (loopback and a spare port only);
//   - ROGUE_PLAY_CONTROL_URL is unset;
//   - a `--port` or `--url` argument or RP_*_LIVE_PORT naming a port a real install listens
//     on ends the program.
// A test with a fake server still passes that server's URL to its client, as before.
//
// Not covered: a URL written in code or passed as a bare argument, and a test that later
// unsets CA_CONTROL_URL or makes it invalid (the client then falls back to the default).
// The Bench Lab web panel starts on a hard-coded default until it is given an endpoint.

namespace rp::dashboard::test {

// The closed port CA_CONTROL_URL was pointed at.
int closed_control_port();

}  // namespace rp::dashboard::test

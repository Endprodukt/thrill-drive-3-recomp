// What the Linux build has beside the Windows calls of win32/ (docs/LINUX.md).
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

// a web request (net.cpp): false when nobody answered; status: the server's number; headers: lines ended by \r\n
bool td3_http(const std::string &verb, const std::string &url, const std::string &headers, const std::string &send, std::string &body, int &status);
// an answer without an end (net.cpp): until `take` or `stop` ends it, or nothing has come for 80 seconds
bool td3_stream(const std::string &url, const std::function<bool(const char *, size_t)> &take, const std::atomic<bool> *stop, int &status);
// the IPv4 addresses of the network cards that are up
std::vector<std::string> td3_adapter_ips();
// a number that changes when a pad or wheel comes or goes (input.cpp)
unsigned td3_joysticks();

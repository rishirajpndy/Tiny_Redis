


















#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <functional>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <iostream>

#pragma comment(lib, "ws2_32.lib")

#ifndef FD_SETSIZE
#define FD_SETSIZE 2048
#endif

constexpr int PORT = 6379;
constexpr int RECV_SIZE = 4096;




static std::string respSimpleString(const std::string& s) {
    return "+" + s + "\r\n";
}
static std::string respError(const std::string& s) {
    return "-" + s + "\r\n";
}
static std::string respInteger(long long n) {
    return ":" + std::to_string(n) + "\r\n";
}
static std::string respBulkString(const std::string& s) {
    return "$" + std::to_string(s.size()) + "\r\n" + s + "\r\n";
}
static std::string respNullBulkString() { return "$-1\r\n"; }
static std::string respEmptyArray() { return "*0\r\n"; }




static int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

static bool toInt(const std::string& s, long long& out) {
    if (s.empty()) return false;
    try {
        size_t pos = 0;
        out = std::stoll(s, &pos);
        return pos == s.size();
    } catch (...) {
        return false;
    }
}

static std::string toLower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return r;
}




struct KeyEntry {
    std::string value;
    bool hasExpiry = false;
    int64_t expiryMs = 0;
};

static std::unordered_map<std::string, KeyEntry> g_store;

static bool isExpired(const KeyEntry& e) {
    return e.hasExpiry && e.expiryMs <= nowMs();
}








static bool readLine(const std::string& buf, size_t& pos, std::string& line) {
    size_t end = buf.find("\r\n", pos);
    if (end == std::string::npos) return false;
    line = buf.substr(pos, end - pos);
    pos = end + 2;
    return true;
}


static bool readInt(const std::string& buf, size_t& pos, long long& val) {
    std::string line;
    if (!readLine(buf, pos, line)) return false;
    if (line.empty()) return false;
    size_t i = 0;
    bool neg = false;
    if (line[0] == '-') { neg = true; i = 1; }
    if (i == line.size()) return false;
    long long v = 0;
    for (; i < line.size(); ++i) {
        if (!std::isdigit((unsigned char)line[i])) return false;
        v = v * 10 + (line[i] - '0');
    }
    val = neg ? -v : v;
    return true;
}




static bool parseRespArray(const std::string& buf, size_t& pos,
                           std::vector<std::string>& args, std::string& err) {
    if (pos >= buf.size()) return false;
    if (buf[pos] != '*') { err = "expected RESP array"; return false; }
    ++pos; 
    long long count = 0;
    if (!readInt(buf, pos, count)) return false;
    if (count < 0) { err = "negative array count"; return false; }
    args.clear();
    args.reserve((size_t)count);
    for (long long i = 0; i < count; ++i) {
        if (pos >= buf.size() || buf[pos] != '$') { err = "expected bulk string"; return false; }
        ++pos; 
        long long len = 0;
        if (!readInt(buf, pos, len)) return false;
        if (len < 0) { args.push_back(""); continue; } 
        if (buf.size() - pos < (size_t)len + 2) return false; 
        args.push_back(buf.substr(pos, (size_t)len));
        pos += (size_t)len + 2; 
    }
    return true;
}



static bool parseInline(const std::string& buf, size_t& pos,
                        std::vector<std::string>& args) {
    size_t end = buf.find("\r\n", pos);
    if (end == std::string::npos) return false;
    std::string line = buf.substr(pos, end - pos);
    pos = end + 2;
    args.clear();
    std::istringstream iss(line);
    std::string word;
    while (iss >> word) args.push_back(word);
    return true;
}




using CmdHandler = std::function<std::string(std::vector<std::string>&)>;

static std::string cmdPing(std::vector<std::string>& args) {
    if (args.size() >= 2) return respBulkString(args[1]);
    return respSimpleString("PONG");
}

static std::string cmdEcho(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'echo' command");
    return respBulkString(args[1]);
}

static std::string cmdSet(std::vector<std::string>& args) {
    
    if (args.size() < 3) return respError("ERR wrong number of arguments for 'set' command");
    KeyEntry e;
    e.value = args[2];
    for (size_t i = 3; i + 1 < args.size();) {
        if (toLower(args[i]) == "ex") {
            long long sec = 0;
            if (!toInt(args[i + 1], sec) || sec < 0)
                return respError("ERR invalid expire time in 'set' command");
            e.hasExpiry = true;
            e.expiryMs = nowMs() + sec * 1000;
            i += 2;
        } else {
            ++i;
        }
    }
    g_store[args[1]] = e;
    return respSimpleString("OK");
}

static std::string cmdGet(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'get' command");
    auto it = g_store.find(args[1]);
    if (it == g_store.end() || isExpired(it->second)) {
        if (it != g_store.end() && isExpired(it->second)) g_store.erase(it);
        return respNullBulkString();
    }
    return respBulkString(it->second.value);
}

static std::string cmdDel(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'del' command");
    long long removed = 0;
    for (size_t i = 1; i < args.size(); ++i) {
        if (g_store.erase(args[i])) ++removed;
    }
    return respInteger(removed);
}

static std::string cmdExists(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'exists' command");
    long long n = 0;
    for (size_t i = 1; i < args.size(); ++i) {
        auto it = g_store.find(args[i]);
        if (it != g_store.end() && !isExpired(it->second)) ++n;
    }
    return respInteger(n);
}

static std::string cmdExpire(std::vector<std::string>& args) {
    if (args.size() < 3) return respError("ERR wrong number of arguments for 'expire' command");
    auto it = g_store.find(args[1]);
    if (it == g_store.end() || isExpired(it->second)) return respInteger(0);
    long long sec = 0;
    if (!toInt(args[2], sec)) return respError("ERR value is not an integer or out of range");
    it->second.hasExpiry = true;
    it->second.expiryMs = nowMs() + sec * 1000;
    return respInteger(1);
}

static std::string cmdTtl(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'ttl' command");
    auto it = g_store.find(args[1]);
    if (it == g_store.end() || isExpired(it->second)) {
        if (it != g_store.end() && isExpired(it->second)) g_store.erase(it);
        return respInteger(-2);
    }
    if (!it->second.hasExpiry) return respInteger(-1);
    int64_t ttl = (it->second.expiryMs - nowMs()) / 1000;
    if (ttl < 0) ttl = 0;
    return respInteger((long long)ttl);
}

static std::string cmdKeys(std::vector<std::string>& args) {
    std::string pattern = (args.size() >= 2) ? args[1] : "*";
    std::vector<std::string> result;
    for (const auto& kv : g_store) {
        if (isExpired(kv.second)) continue;
        if (pattern == "*" || kv.first.find(pattern) != std::string::npos)
            result.push_back(kv.first);
    }
    std::string out = "*" + std::to_string(result.size()) + "\r\n";
    for (const auto& k : result)
        out += "$" + std::to_string(k.size()) + "\r\n" + k + "\r\n";
    return out;
}

static std::string cmdFlushall(std::vector<std::string>& args) {
    g_store.clear();
    return respSimpleString("OK");
}

static std::string cmdIncr(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'incr' command");
    std::string key = args[1];
    long long v = 0;
    auto it = g_store.find(key);
    if (it != g_store.end() && !isExpired(it->second)) {
        long long parsed = 0;
        if (!toInt(it->second.value, parsed)) return respError("ERR value is not an integer");
        v = parsed;
    }
    v++;
    g_store[key].value = std::to_string(v);
    return respInteger(v);
}

static std::string cmdType(std::vector<std::string>& args) {
    if (args.size() < 2) return respError("ERR wrong number of arguments for 'type' command");
    auto it = g_store.find(args[1]);
    if (it == g_store.end() || isExpired(it->second)) {
        if (it != g_store.end() && isExpired(it->second)) g_store.erase(it);
        return respSimpleString("none");
    }
    return respSimpleString("string");
}

static std::string cmdInfo(std::vector<std::string>& args) {
    long long keys = 0;
    for (const auto& kv : g_store)
        if (!isExpired(kv.second)) ++keys;
    std::string info =
        "redis_version:tinyredis-1.0.0\r\n"
        "redis_mode:standalone\r\n"
        "os:Windows\r\n"
        "tcp_port:" + std::to_string(PORT) + "\r\n"
        "connected_clients:0\r\n"
        "keyspace:db0:" + std::to_string(keys) + "\r\n";
    return respBulkString(info);
}

static std::string cmdQuit(std::vector<std::string>&) {
    return respSimpleString("OK");
}

static std::string cmdUnknown(std::vector<std::string>&) {
    return respError("ERR unknown command");
}

static std::string dispatchCommand(std::vector<std::string>& args) {
    if (args.empty()) return respError("ERR empty command");
    static const std::unordered_map<std::string, CmdHandler> cmds = {
        {"ping", cmdPing},   {"echo", cmdEcho}, {"set", cmdSet},  {"get", cmdGet},
        {"del", cmdDel},     {"exists", cmdExists}, {"expire", cmdExpire},
        {"ttl", cmdTtl},     {"keys", cmdKeys},     {"flushall", cmdFlushall},
        {"incr", cmdIncr},   {"type", cmdType},     {"info", cmdInfo},
        {"quit", cmdQuit},
    };
    auto it = cmds.find(toLower(args[0]));
    if (it == cmds.end()) return cmdUnknown(args);
    return it->second(args);
}




struct Client {
    SOCKET sock = INVALID_SOCKET;
    std::string inbuf;
    std::string outbuf;
    bool closed = false;
    bool quit = false;
};




static bool setNonBlocking(SOCKET s) {
    u_long mode = 1;
    return ioctlsocket(s, FIONBIO, &mode) == NO_ERROR;
}

int main() {
    
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 1;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        std::cerr << "socket() failed: " << WSAGetLastError() << "\n";
        WSACleanup();
        return 1;
    }

    
    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&opt), sizeof(opt));

    setNonBlocking(listenSock);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(PORT);

    if (bind(listenSock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "bind() failed on port " << PORT
                  << ": " << WSAGetLastError() << "\n";
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    if (listen(listenSock, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "listen() failed: " << WSAGetLastError() << "\n";
        closesocket(listenSock);
        WSACleanup();
        return 1;
    }

    std::cout << "tinyredis listening on port " << PORT << "\n";
    std::cout << "  Try: redis-cli -p " << PORT << " PING\n";

    std::vector<Client> clients;

    while (true) {
        fd_set readfds, writefds;
        FD_ZERO(&readfds);
        FD_ZERO(&writefds);
        FD_SET(listenSock, &readfds);

        SOCKET maxSock = listenSock;
        for (const auto& c : clients) {
            if (c.closed) continue;
            FD_SET(c.sock, &readfds);
            if (!c.outbuf.empty()) FD_SET(c.sock, &writefds);
            if (c.sock > maxSock) maxSock = c.sock;
        }

        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 50000; 

        int rv = select(0, &readfds, &writefds, nullptr, &tv);
        if (rv == SOCKET_ERROR) {
            std::cerr << "select() failed: " << WSAGetLastError() << "\n";
            break;
        }

        
        if (FD_ISSET(listenSock, &readfds)) {
            sockaddr_in clientAddr{};
            int clientAddrLen = (int)sizeof(clientAddr);
            SOCKET clientSock =
                accept(listenSock, (sockaddr*)&clientAddr, &clientAddrLen);
            if (clientSock != INVALID_SOCKET) {
                setNonBlocking(clientSock);
                clients.push_back(Client{clientSock, "", "", false, false});
                std::cout << "[client connected] sock=" << clientSock << "\n";
            }
        }

        
        for (auto it = clients.begin(); it != clients.end();) {
            if (it->closed) {
                closesocket(it->sock);
                std::cout << "[client disconnected] sock=" << it->sock << "\n";
                it = clients.erase(it);
                continue;
            }

            SOCKET s = it->sock;
            bool remove = false;

            
            if (FD_ISSET(s, &readfds)) {
                char buf[RECV_SIZE];
                int n = recv(s, buf, RECV_SIZE, 0);
                if (n == 0) {
                    
                    remove = true;
                } else if (n == SOCKET_ERROR) {
                    int err = WSAGetLastError();
                    if (err != WSAEWOULDBLOCK) {
                        std::cerr << "[recv error] sock=" << s
                                  << " err=" << err << "\n";
                        remove = true;
                    }
                } else if (n > 0) {
                    it->inbuf.append(buf, (size_t)n);

                    
                    size_t pos = 0;
                    while (pos < it->inbuf.size()) {
                        size_t start = pos;
                        std::vector<std::string> args;
                        std::string err;
                        bool ok = false;

                        if (!it->inbuf.empty() && it->inbuf[pos] == '*')
                            ok = parseRespArray(it->inbuf, pos, args, err);
                        else
                            ok = parseInline(it->inbuf, pos, args);

                        if (!ok) {
                            
                            pos = start;
                            break;
                        }

                        std::string response = dispatchCommand(args);
                        it->outbuf += response;

                        if (!args.empty() && toLower(args[0]) == "quit") {
                            it->quit = true;
                            break;
                        }
                    }
                    it->inbuf.erase(0, pos);
                }
            }

            
            if (!remove && !it->quit && !it->outbuf.empty() &&
                FD_ISSET(s, &writefds)) {
                int n = send(s, it->outbuf.data(), (int)it->outbuf.size(), 0);
                if (n == SOCKET_ERROR) {
                    int err = WSAGetLastError();
                    if (err != WSAEWOULDBLOCK) {
                        std::cerr << "[send error] sock=" << s
                                  << " err=" << err << "\n";
                        remove = true;
                    }
                } else if (n > 0) {
                    it->outbuf.erase(0, (size_t)n);
                }
            }

            
            if (!remove && it->quit && it->outbuf.empty()) {
                remove = true;
            }

            if (remove) {
                if (!it->outbuf.empty()) {
                    send(s, it->outbuf.data(), (int)it->outbuf.size(), 0);
                }
                closesocket(s);
                std::cout << "[client disconnected] sock=" << s << "\n";
                it = clients.erase(it);
                continue;
            }

            ++it;
        }
    }

    
    for (auto& c : clients) closesocket(c.sock);
    closesocket(listenSock);
    WSACleanup();
    return 0;
}

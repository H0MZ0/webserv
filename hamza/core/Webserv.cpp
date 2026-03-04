#include "../include/Webserv.hpp"
#include "../include/Config.hpp"
#include "../include/Router.hpp"
#include <csignal>
#include <poll.h>
#include <sstream>
#include <unistd.h>

// ─── Constructor / Destructor ────────────────────────────────────────────────

Webserv::Webserv(const std::vector<Server>& servers) : _servers(servers) {}

Webserv::~Webserv() {
    for (size_t i = 0; i < _listenFds.size(); i++)
        close(_listenFds[i]);
    for (std::map<int,Client>::iterator it = _clients.begin();
         it != _clients.end(); ++it)
        close(it->second.fd);
}

// ─── Read from a client fd ───────────────────────────────────────────────────

void Webserv::_readClient(int fd) {
    char buf[8192];
    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) {
        _closeClient(fd);
        return;
    }

    Client& c = _clients[fd];
    c.readBuf.append(buf, (size_t)n);

    // FIX: enforce body size limit — reject oversized requests before parsing
    int srvIdx = _fdToSrv.count(fd) ? _fdToSrv[fd] : 0;
    const Server& srv0 = _servers[(size_t)srvIdx];
    size_t maxBody = srv0.getClientMaxBodySize();
    if (c.readBuf.size() > maxBody + 8192) {  // 8192 headroom for headers
        // Send 413 and close
        Response r413(413, "Request Entity Too Large", "text/plain");
        c.writeBuf   = r413.toString();
        c.state      = STATE_WRITING;
        c.shouldClose = true;
        return;
    }

    // Delegate parsing to RequestParser (http/RequestParser.cpp)
    // It sets c.state = STATE_REQUEST_READY when done
    extern void parseRequest(Client& c);
    parseRequest(c);

    if (c.state == STATE_REQUEST_READY) {
        // Find which server this client belongs to.
        // FIX: virtual-host dispatch — if multiple servers share the same port,
        // pick the one whose server_name matches the Host header.
        int srvIdx = _fdToSrv.count(fd) ? _fdToSrv[fd] : 0;
        std::string host = c.request.getHeader("host");
        // strip port from host ("localhost:8080" -> "localhost")
        size_t colon = host.find(':');
        if (colon != std::string::npos) host = host.substr(0, colon);
        // search all servers bound to the same port for a server_name match
        int listenPort = _servers[(size_t)srvIdx].getPort();
        for (size_t si = 0; si < _servers.size(); si++) {
            if (_servers[si].getPort() == listenPort &&
                _servers[si].getServerName() == host) {
                srvIdx = (int)si;
                break;
            }
        }
        const Server& srv = _servers[(size_t)srvIdx];

        Router router;
        Response resp = router.handleRequest(c.request, srv);

        // Check Connection header
        std::string conn = c.request.getHeader("connection");
        if (conn == "close" || c.request.getHttpVersion() == "HTTP/1.0")
            c.shouldClose = true;

        if (!c.shouldClose)
            resp.addHeader("Connection", "keep-alive");
        else
            resp.addHeader("Connection", "close");

        c.writeBuf = resp.toString();
        c.state    = STATE_WRITING;
    }
}

// ─── Write to a client fd ────────────────────────────────────────────────────

void Webserv::_writeClient(int fd) {
    Client& c = _clients[fd];
    if (c.writeBuf.empty()) {
        if (c.shouldClose)
            _closeClient(fd);
        else {
            // Keep-alive: reset for next request
            c.state        = STATE_READING_HEADERS;
            c.headersParsed = false;
            c.contentLength = 0;
            c.readBuf.clear();
            c.request       = Request();
        }
        return;
    }

    ssize_t n = send(fd, c.writeBuf.c_str(), c.writeBuf.size(), MSG_NOSIGNAL);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return;
        _closeClient(fd);
        return;
    }
    c.writeBuf.erase(0, (size_t)n);

    if (c.writeBuf.empty()) {
        if (c.shouldClose)
            _closeClient(fd);
        else {
            c.state         = STATE_READING_HEADERS;
            c.headersParsed = false;
            c.contentLength = 0;
            c.readBuf.clear();
            c.request       = Request();
        }
    }
}

// ─── Close and remove a client ───────────────────────────────────────────────

void Webserv::_closeClient(int fd) {
    close(fd);
    _clients.erase(fd);
    _fdToSrv.erase(fd);
}

// ─── Main event loop ─────────────────────────────────────────────────────────

void Webserv::run() {
    _bindAll();

    while (true) {
        std::vector<struct pollfd> pfds;
        std::vector<int>          fdIndex;
        _buildPollSet(pfds, fdIndex);

        // FIX: guard against empty poll set (UB to pass &pfds[0] on empty vector)
        if (pfds.empty()) { usleep(10000); continue; }

        int ready = poll(&pfds[0], (nfds_t)pfds.size(), 5000);
        if (ready < 0) {
            if (errno == EINTR) continue;
            std::cerr << "poll() error: " << strerror(errno) << std::endl;
            break;
        }

        for (size_t i = 0; i < pfds.size(); i++) {
            if (pfds[i].revents == 0) continue;

            int evFd = fdIndex[i];

            // Check if it's one of the listening sockets
            bool isListening = false;
            for (size_t j = 0; j < _listenFds.size(); j++) {
                if (_listenFds[j] == evFd) {
                    if (pfds[i].revents & POLLIN)
                        _acceptNew(evFd, (int)j);
                    isListening = true;
                    break;
                }
            }
            if (isListening) continue;

            // Client fd
            if (pfds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                _closeClient(evFd);
                continue;
            }
            if (pfds[i].revents & POLLIN)
                _readClient(evFd);
            if (_clients.count(evFd) && (pfds[i].revents & POLLOUT))
                _writeClient(evFd);
        }
    }
}

// ─── Entry point ─────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    signal(SIGPIPE, SIG_IGN);   // Don't crash on broken pipe

    std::string configFile = "webserv.conf";
    if (argc >= 2)
        configFile = argv[1];

    try {
        std::vector<Server> servers = Config::parse(configFile);
        Webserv ws(servers);
        ws.run();
    } catch (std::exception& e) {
        std::cerr << "Fatal: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}

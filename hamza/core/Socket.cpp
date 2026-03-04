// Socket utility — low-level TCP helpers used by Webserv
#include "../include/Webserv.hpp"
#include <sstream>

// Set a file descriptor to non-blocking mode
// Called on every accept()'d client fd and every listening socket
static int setNonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

// Create, bind and listen on a TCP socket for one Server config entry.
// Returns the listening fd on success, throws on error.
int Webserv::_bindServer(const Server& srv) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd < 0)
        throw std::runtime_error(std::string("socket(): ") + strerror(errno));

    // Allow immediate reuse of the port after restart
    int opt = 1;
    if (setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        close(listenFd);
        throw std::runtime_error(std::string("setsockopt(): ") + strerror(errno));
    }

    if (setNonBlocking(listenFd) < 0) {
        close(listenFd);
        throw std::runtime_error("fcntl() non-blocking failed");
    }

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons((uint16_t)srv.getPort());
    addr.sin_addr.s_addr = inet_addr(srv.getHost().c_str());
    if (addr.sin_addr.s_addr == INADDR_NONE)
        addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(listenFd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(listenFd);
        std::ostringstream msg;
        msg << "bind() port " << srv.getPort() << ": " << strerror(errno);
        throw std::runtime_error(msg.str());
    }

    if (listen(listenFd, SOMAXCONN) < 0) {
        close(listenFd);
        throw std::runtime_error(std::string("listen(): ") + strerror(errno));
    }

    std::cout << "Listening on " << srv.getHost()
              << ":" << srv.getPort() << std::endl;
    return listenFd;
}

void Webserv::_bindAll() {
    for (size_t i = 0; i < _servers.size(); i++) {
        int fd = _bindServer(_servers[i]);
        _listenFds.push_back(fd);
    }
}

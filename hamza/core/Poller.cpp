// Poller — builds the poll(2) fd set and dispatches accept() for new clients
#include "../include/Webserv.hpp"
#include <sys/socket.h>
#include <netinet/in.h>

// Build the array of pollfd structs for the next poll() call.
// fdIndex maps pfd array position -> fd value so we can identify which fd fired.
void Webserv::_buildPollSet(std::vector<struct pollfd>& pfds,
                             std::vector<int>& fdIndex)
{
    pfds.clear();
    fdIndex.clear();

    // Listening sockets — always watch for POLLIN (new connections)
    for (size_t i = 0; i < _listenFds.size(); i++) {
        struct pollfd pfd;
        pfd.fd      = _listenFds[i];
        pfd.events  = POLLIN;
        pfd.revents = 0;
        pfds.push_back(pfd);
        fdIndex.push_back(_listenFds[i]);
    }

    // Client sockets
    for (std::map<int, Client>::iterator it = _clients.begin();
         it != _clients.end(); ++it)
    {
        Client& c = it->second;
        struct pollfd pfd;
        pfd.fd      = c.fd;
        pfd.events  = 0;
        pfd.revents = 0;

        if (c.state == STATE_READING_HEADERS || c.state == STATE_READING_BODY)
            pfd.events |= POLLIN;
        if (c.state == STATE_WRITING && !c.writeBuf.empty())
            pfd.events |= POLLOUT;

        pfds.push_back(pfd);
        fdIndex.push_back(c.fd);
    }
}

// Accept a new connection on a listening fd and store it as a Client
void Webserv::_acceptNew(int listenFd, int srvIdx) {
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    int clientFd = accept(listenFd, (struct sockaddr*)&addr, &len);
    if (clientFd < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            std::cerr << "accept() failed: " << strerror(errno) << std::endl;
        return;
    }

    // Set non-blocking
    int flags = fcntl(clientFd, F_GETFL, 0);
    fcntl(clientFd, F_SETFL, flags | O_NONBLOCK);

    // Store remote address in string form for CGI REMOTE_ADDR
    char ipStr[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr.sin_addr, ipStr, sizeof(ipStr));

    Client c(clientFd);
    c.request.setRemoteAddr(ipStr);
    _clients[clientFd] = c;
    _fdToSrv[clientFd] = srvIdx;
}

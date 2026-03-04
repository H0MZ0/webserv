#ifndef WEBSERV_HPP
#define WEBSERV_HPP

#include "Server.hpp"
#include "Client.hpp"
#include <vector>
#include <map>
#include <poll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <cerrno>
#include <iostream>

class Webserv {
public:
    explicit Webserv(const std::vector<Server>& servers);
    ~Webserv();

    void run();   // main poll() loop — never returns unless fatal error

private:
    std::vector<Server>      _servers;
    std::vector<int>         _listenFds;    // one per server
    std::map<int, Client>    _clients;
    std::map<int, int>       _fdToSrv;      // clientFd -> index in _servers

    // Setup
    void _bindAll();
    int  _bindServer(const Server& srv);

    // I/O helpers
    void _acceptNew(int listenFd, int srvIdx);
    void _readClient(int fd);
    void _writeClient(int fd);
    void _closeClient(int fd);

    // Builds poll set from current state
    void _buildPollSet(std::vector<struct pollfd>& pfds,
                       std::vector<int>& fdIndex);
};

#endif

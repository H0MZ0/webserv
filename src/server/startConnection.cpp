#include "../webserver.hpp"
#include "../http/HttpResponse.hpp"

void nonblocking(int fd)
{
    int nb = fcntl(fd, F_GETFL, 0);
    if(nb == -1)
        throw std::runtime_error("Failed to get rules for user " + intToString(fd));
    if(fcntl(fd, F_SETFL, nb | O_NONBLOCK) == -1)
        throw std::runtime_error("Failed to set rules for user " + intToString(fd));
}

void handleCGITimeout(std::map<int, ClientInfo>::iterator& it, int fdepoll, std::map<int, int>& cgiToClient, std::map<int, ClientInfo>& map)
{
    logWarning("⏳ CGI Timeout, killing CGI for client ID: " + intToString(it->first));

    int readFd = it->second.cgi.getReadFd();

    if (readFd != -1)
    {
        epoll_ctl(fdepoll, EPOLL_CTL_DEL, readFd, NULL);
        cgiToClient.erase(readFd);
    }

    it->second.is_cgi_running = false;

    it->second.req.setStatusCode(504);
    it->second.req.setError();

    HttpResponse response(it->second.req, *it->second.selected, it->first, fdepoll, cgiToClient, map);
    it->second.headers = response.buildResponse();
    it->second.resp_read = 0;

    struct epoll_event ev_client;
    ev_client.events = EPOLLOUT;
    ev_client.data.fd = it->first;

    epoll_ctl(fdepoll, EPOLL_CTL_MOD, it->first, &ev_client);

    ++it;
}

void checkTimeouts(std::map<int, ClientInfo>& map, int fdepoll, std::map<int, int>& cgiToClient)
{
    std::map<int, ClientInfo>::iterator it = map.begin();
    while (it != map.end())
    {
        if (it->second.is_cgi_running && it->second.cgi.checkTimeout())
        {
            handleCGITimeout(it, fdepoll, cgiToClient, map);
            continue;
        }
        if (time(NULL) - it->second.cltime > 10)
        {
            logWarning("⏳ User was silent too long, removing ID: " + intToString(it->first));
            close(it->first);
            std::remove(it->second.path.c_str());
            map.erase(it++);
        }
        else
            ++it;
    }
    g_sessionManager.cleanup();
}

void handleNewConnection(std::map<int, ClientInfo>& map, int fdepoll, int fd, const std::vector<Server*>& candidates)
{
    while(1)
    {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0)
            break;
        log("New user arrived:  (ID: " + intToString(client_fd) + ")");
        nonblocking(client_fd);
        struct epoll_event newcl;
        newcl.data.fd = client_fd;
        newcl.events = EPOLLIN;
        epoll_ctl(fdepoll, EPOLL_CTL_ADD, client_fd, &newcl);

        ClientInfo client;
        std::stringstream ss;
        ss << "/tmp/request_" << client_fd << ".txt";
        client.path = ss.str();
        client.candidates = candidates;
        client.selected = NULL;
        client.cltime = time(0);
        if (!candidates.empty())// this should change 
            client.req.setServerConfig(candidates[0]);
        map[client_fd] = client;
    }
}

void processCgiEvent(int event_fd, uint32_t event_flags, std::map<int, int>& cgiToClient, std::map<int, ClientInfo>& map, int fdepoll)
{
    int client_fd = cgiToClient[event_fd];

    if (map.find(client_fd) == map.end() || !map[client_fd].is_cgi_running || 
       (map[client_fd].cgi.getReadFd() != event_fd && map[client_fd].cgi.getWriteFd() != event_fd)) {
        epoll_ctl(fdepoll, EPOLL_CTL_DEL, event_fd, NULL);
        close(event_fd);
        cgiToClient.erase(event_fd);
        return; 
    }

    if (event_flags & EPOLLOUT) {
        if (map[client_fd].cgi.writeBodyChunk() == -1) {
            epoll_ctl(fdepoll, EPOLL_CTL_DEL, event_fd, NULL);
            cgiToClient.erase(event_fd);
        }
    }
    
    if (event_flags & (EPOLLIN | EPOLLHUP | EPOLLERR)) {
        map[client_fd].cgi.readOutputChunk();
        
        if (map[client_fd].cgi.getReadFd() == -1) {
            map[client_fd].cgi.parseOutput();
            map[client_fd].is_cgi_running = false;
            map[client_fd].cgi.isDone(); 
            
            HttpResponse response(map[client_fd].req, *map[client_fd].selected, client_fd, fdepoll, cgiToClient, map);
            
            std::string sessionID = g_sessionManager.startSession(map[client_fd].req);
            response.setHeader("Set-Cookie", g_sessionManager.buildSetCookieHeader(sessionID));
            
            map[client_fd].headers = response.generateCgiResponse(map[client_fd].cgi);
            map[client_fd].resp_read = 0;
            
            epoll_ctl(fdepoll, EPOLL_CTL_DEL, event_fd, NULL);
            cgiToClient.erase(event_fd);
            
            struct epoll_event ev_client;
            ev_client.events = EPOLLOUT;
            ev_client.data.fd = client_fd;
            epoll_ctl(fdepoll, EPOLL_CTL_MOD, client_fd, &ev_client);
        }
    }
}

void startConnection(ListenFdMap &listenFdToServers, int fdepoll)
{
    std::map<int , ClientInfo> map;
    std::map<int, int> cgiToClient; 
    int waitepoll;

    while (g_server_running)
    {
        struct epoll_event events[12];
        waitepoll = epoll_wait(fdepoll, events, 12, 5000);
        if (waitepoll == -1) continue;

        for (int i = 0; i < waitepoll; ++i)
        {
            int event_fd = events[i].data.fd;

            if (cgiToClient.find(event_fd) != cgiToClient.end()) 
            {
                processCgiEvent(event_fd, events[i].events, cgiToClient, map, fdepoll);
                continue; 
            }

            ListenFdMap::iterator tmp = listenFdToServers.find(event_fd);
            if (tmp != listenFdToServers.end()) {
                handleNewConnection(map, fdepoll, event_fd, tmp->second);
            } else {
                if (events[i].events & EPOLLIN)
                    handleClientRead(map, fdepoll, event_fd, cgiToClient);
                if ((events[i].events & EPOLLOUT) && map.find(event_fd) != map.end())
                    handleClientWrite(map, event_fd);
            }
        }
        checkTimeouts(map, fdepoll, cgiToClient);
    }
    cleanupAndExit(map, fdepoll, listenFdToServers);
}

void closeListenSockets(ListenFdMap &listenFdToServers, std::string message)
{
    for (ListenFdMap::iterator it = listenFdToServers.begin(); it != listenFdToServers.end(); ++it)
    {
        close(it->first);
    }
    throw std::runtime_error(message);
}

void startListenSocket(std::vector<Server> &servers, ListenFdMap &listenFdToServers)
{
    int fdepoll, fd, opt;
    std::map<std::string, int> UrlToFd;

    fdepoll = epoll_create(1);
    if(fdepoll == -1)
        throw std::runtime_error("Failed to build main organizer");
    for (size_t i = 0; i < servers.size(); i++)
    {
        std::string Url = servers[i].gethost() + ":" + intToString(servers[i].getport());
        std::map<std::string, int>::iterator found = UrlToFd.find(Url);
        if (found != UrlToFd.end())
        {
            listenFdToServers[found->second].push_back(&servers[i]);
            log("Additional virtual host ready on " + Url);
            continue;
        }
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd == -1)
            closeListenSockets(listenFdToServers, "Failed to build entrance socket");
        nonblocking(fd);
        opt = 1;
        if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
            closeListenSockets(listenFdToServers, "Failed to configure option socket");
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = inet_addr((servers[i].gethost()).c_str());
        address.sin_port = htons(servers[i].getport());
        if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0)
            closeListenSockets(listenFdToServers, "Failed to bind entrance to " + Url);
        if (listen(fd, 10) < 0)
            closeListenSockets(listenFdToServers, "Failed to listen at entrance ");
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        if(epoll_ctl(fdepoll, EPOLL_CTL_ADD, fd, &ev) < 0)
            closeListenSockets(listenFdToServers, "Failed added fd to epoll" + Url);
        UrlToFd[Url] = fd;
        listenFdToServers[fd].push_back(&servers[i]);
        log("Ready for users on " + Url);
    }
    startConnection(listenFdToServers, fdepoll);
}

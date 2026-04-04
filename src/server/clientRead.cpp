#include "../webserver.hpp"

Session g_sessionManager;

void setMapResponse(std::map<int, ClientInfo>& map, int fd, std::vector<Server>& servers, int fdepoll)
{
    std::string seassionID = g_sessionManager.startSession(map[fd].req);
    std::string cookieStr = g_sessionManager.buildSetCookieHeader(seassionID);
    HttpResponse response(map[fd].req, servers[map[fd].ServerIndex]);
    response.setHeader("Set-Cookie", cookieStr);
    map[fd].headers = response.buildResponse();
    map[fd].body_path = response.getResponseFilePath();
    map[fd].resp_read = 0;
    
    struct epoll_event ch_ev;
    ch_ev.data.fd = fd;
    ch_ev.events = EPOLLOUT;
    epoll_ctl(fdepoll, EPOLL_CTL_MOD, fd, &ch_ev);
}

void handleClientRead(std::map<int, ClientInfo>& map, int fdepoll, int fd, std::vector<Server>& servers)
{
    char buffer[131072] = {0};
    ssize_t bytes_read = recv(fd, buffer, sizeof(buffer) - 1, 0);
    map[fd].cltime = time(0);
    
    if (bytes_read > 0)
    {
        std::ofstream req((map[fd].path).c_str(), std::ios::app);
        if(!req.is_open())
        {
            logError("Failed to save incoming info for user: " + intToString(fd));
            closeClient(fd, map); 
            return; 
        }
        req.write(buffer, bytes_read);
        req.close();
        
        std::string chunk(buffer, bytes_read);
        map[fd].req.feed(chunk);
        
        if (map[fd].req.isFinished())
        {
            logSuccess("Finished reading incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, servers, fdepoll);
        }
        else if (map[fd].req.hasError())
        {
            logError("Issue understanding incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, servers, fdepoll);
        }
    }
    else if(bytes_read == 0)
    {
        logClose("User left quietly, ID: " + intToString(fd));
        closeClient(fd, map);
    }
}
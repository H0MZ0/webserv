#include "../webserver.hpp"

Session g_sessionManager;

std::string stripPort(const std::string& host)
{
    size_t colon = host.find(':');
    if (colon == std::string::npos)
        return host;
    return host.substr(0, colon);
    /*
    "example.com"        → colon = npos → return "example.com"  ✓
    "example.com:8080"   → colon = 11   → return "example.com"  ✓
    */
}


Server* pickServerByHost(const std::vector<Server*>& candidates, const HttpRequest& req)
{
    const std::map<std::string, std::string>& headers = req.getHeaders();
    std::map<std::string, std::string>::const_iterator hostIt = headers.find("host");

    std::string cleanedHost;
    if (hostIt != headers.end())
        cleanedHost = stripPort(hostIt->second);
    // in http 1.0 i snor obligatoir sending  host with reqeust 
    if (!cleanedHost.empty())
    {
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            std::vector<std::string>& names = candidates[i]->getservernames();
            for (size_t j = 0; j < names.size(); ++j)
            {
                if (names[j] == cleanedHost)
                    return candidates[i];
            }
        }
    }
    logWarning("Host header no match found, defaulting to first server candidate for user request");
    return candidates[0];
}

void setMapResponse(std::map<int, ClientInfo>& map, int fd, int fdepoll)
{
    ClientInfo& client = map[fd];

    client.selected = pickServerByHost(client.candidates, client.req);
    client.req.setServerConfig(client.selected);

    std::string seassionID = g_sessionManager.startSession(client.req);
    std::string cookieStr = g_sessionManager.buildSetCookieHeader(seassionID);
    HttpResponse response(client.req, *client.selected);
    response.setHeader("Set-Cookie", cookieStr);
    client.headers = response.buildResponse();
    client.body_path = response.getResponseFilePath();
    client.resp_read = 0;
    client.reqfile.close(); //if (client.reqfile.is_open()) 

    struct epoll_event ch_ev;
    ch_ev.data.fd = fd;
    ch_ev.events = EPOLLOUT;
    epoll_ctl(fdepoll, EPOLL_CTL_MOD, fd, &ch_ev);
}

void handleClientRead(std::map<int, ClientInfo>& map, int fdepoll, int fd)
{
    char buffer[131072] = {0};
    ssize_t bytes_read = recv(fd, buffer, sizeof(buffer) - 1, 0);
    map[fd].cltime = time(0);
    if (bytes_read > 0)
    {
        if(!map[fd].reqfile.is_open())
        {
            map[fd].reqfile.open((map[fd].path).c_str(), std::ios::app);
            if(!(map[fd].reqfile).is_open())
            {
                logError("Failed to save incoming info for user: " + intToString(fd));
                closeClient(fd, map);
                return;
            }
        }
        map[fd].reqfile.write(buffer, bytes_read);
        std::string chunk(buffer, bytes_read);
        map[fd].req.feed(chunk);
        if (map[fd].req.isFinished())
        {
            logSuccess("Finished reading incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, fdepoll);
        }
        else if (map[fd].req.hasError())
        {
            logError("Issue understanding incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, fdepoll);
        }
    }
    else if(bytes_read == 0 || bytes_read == -1)
        closeClient(fd, map);
}

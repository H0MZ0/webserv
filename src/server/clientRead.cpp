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
                {
                    std::cout << "000orrect" << std::endl;
                    return candidates[i];
                }
            }
        }
    }
    logWarning("Host header no match found, defaulting to first server candidate for user request");
    return candidates[0];
}

void setMapResponse(std::map<int, ClientInfo>& map, int fd, int fdepoll, std::map<int, int>& cgiToClient)
{
    ClientInfo& client = map[fd];

    if(!client.selected)
    {
        client.selected = pickServerByHost(client.candidates, client.req);
        client.req.setServerConfig(client.selected);
    }

    std::string seassionID = g_sessionManager.startSession(client.req);
    std::string cookieStr = g_sessionManager.buildSetCookieHeader(seassionID);
    // 2. Pass all 6 arguments to HttpResponse
    HttpResponse response(client.req, *client.selected, fd, fdepoll, cgiToClient, map);
    response.setHeader("Set-Cookie", cookieStr);

    client.headers = response.buildResponse();
    client.body_path = response.getResponseFilePath();
    client.resp_read = 0;

    // 3. Only set EPOLLOUT if CGI is NOT running (epoll handles CGI completion)
    if (!client.is_cgi_running) {
        struct epoll_event ch_ev;
        ch_ev.data.fd = fd;
        ch_ev.events = EPOLLOUT;
        epoll_ctl(fdepoll, EPOLL_CTL_MOD, fd, &ch_ev);
    }
}


void handleClientRead(std::map<int, ClientInfo>& map, int fdepoll, int fd, std::map<int, int>& cgiToClient)
{
    char buffer[64*1024] = {0};
    ssize_t bytes_read = recv(fd, buffer, sizeof(buffer) - 1, 0);
    map[fd].cltime = time(0);
    if (bytes_read > 0)
    {
        std::string chunk(buffer, bytes_read);
        map[fd].req.feed(chunk);
        if(map[fd].req.headercomplete() && !map[fd].selected)
        {
            map[fd].selected = pickServerByHost(map[fd].candidates, map[fd].req);
            map[fd].req.setServerConfig(map[fd].selected);
        }
        if (map[fd].req.isFinished())
        {
            logSuccess("Finished reading incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, fdepoll, cgiToClient);
        }
        else if (map[fd].req.hasError())
        {
            logError("Issue understanding incoming info for user: " + intToString(fd));
            setMapResponse(map, fd, fdepoll, cgiToClient);
        }
    }
    else if(bytes_read == 0 || bytes_read == -1)
        closeClient(fd, map);
    // here need to close fd of client && delete it from map of client
}

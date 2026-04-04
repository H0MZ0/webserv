#include "../webserver.hpp"

std::string intToString(long long num)
{
    std::stringstream ss;
    ss << num;
    return ss.str();
}

void closefds(std::vector<int> &ListenSockets)
{
    for (size_t i = 0; i < ListenSockets.size(); i++)
    {
        close(ListenSockets[i]);
    }
}

void closeClient(int fd, std::map<int, ClientInfo>& map)
{
    close(fd);
    if(map.find(fd) != map.end())
    {
        std::remove(map[fd].path.c_str());
        map.erase(fd);
    }
}

void cleanupAndExit(std::map<int, ClientInfo>& map, int fdepoll, std::vector<int>& ListenSockets)
{
    log("Tidying up before shutting down...");
    std::map<int, ClientInfo>::iterator it = map.begin();
    while (it != map.end())
    {
        close(it->first);
        std::remove(it->second.path.c_str());
        ++it;
    }
    map.clear();
    close(fdepoll);
    closefds(ListenSockets);
    logSuccess("System shut down cleanly. Goodbye! 👋");
}
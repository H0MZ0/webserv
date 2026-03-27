#include "Server.hpp"
#include "HttpResponse.hpp" 
#include <cstring>
#include <cerrno>
#include <signal.h>
#include <cstdio>

class ClientInfo
{
    public:
    std::string path;
    HttpRequest req;
    int ServerIndex;
    time_t cltime;
    
    // response details
    size_t resp_read;
    std::string headers;
    std::string body_path;
};

// Color codes for clear visual updates
#define COLOR_RED "\033[1;31m"
#define COLOR_GREEN "\033[1;32m"
#define COLOR_YELLOW "\033[1;33m"
#define COLOR_BLUE "\033[1;34m"
#define COLOR_ORANGE "\033[38;5;208m"
#define COLOR_BOLD "\033[1m"
#define COLOR_RESET "\033[0m"

bool g_server_running = true;

void signalHandler(int signum)
{
    (void)signum;
    std::cout << "\n" << COLOR_ORANGE << "[SERVER] Signal received! Initiating safe shutdown..." << COLOR_RESET << std::endl;
    g_server_running = false;
}

static std::string intToString(long long num)
{
    std::stringstream ss;
    ss << num;
    return ss.str();
}

void log(const std::string &message)
{
    time_t now = time(0);
    struct tm *timeinfo = localtime(&now);
    char buffer[30];
    strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);
    std::cout << COLOR_BOLD << "[" << buffer << "] " << COLOR_BLUE << "[INFO]" << COLOR_RESET << COLOR_BOLD << " " << message << COLOR_RESET << std::endl;
}

void logSuccess(const std::string &message)
{
    time_t now = time(0);
    struct tm *timeinfo = localtime(&now);
    char buffer[30];
    strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);
    std::cout << COLOR_BOLD << "[" << buffer << "] " << COLOR_GREEN << "[SUCCESS]" << COLOR_RESET << COLOR_BOLD << " " << message << COLOR_RESET << std::endl;
}

void logError(const std::string &message)
{
    time_t now = time(0);
    struct tm *timeinfo = localtime(&now);
    char buffer[30];
    strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);
    std::cerr << COLOR_BOLD << "[" << buffer << "] " << COLOR_RED << "[ERROR]" << COLOR_RESET << COLOR_BOLD << " " << message << COLOR_RESET << std::endl;
}

void logWarning(const std::string &message)
{
    time_t now = time(0);
    struct tm *timeinfo = localtime(&now);
    char buffer[30];
    strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);
    std::cout << COLOR_BOLD << "[" << buffer << "] " << COLOR_YELLOW << "[WARNING]" << COLOR_RESET << COLOR_BOLD << " " << message << COLOR_RESET << std::endl;
}

void logClose(const std::string &message)
{
    time_t now = time(0);
    struct tm *timeinfo = localtime(&now);
    char buffer[30];
    strftime(buffer, sizeof(buffer), "%d-%m-%Y %H:%M:%S", timeinfo);
    std::cout << COLOR_BOLD << "[" << buffer << "] " << COLOR_ORANGE << "[CLOSED]" << COLOR_RESET << COLOR_BOLD << " " << message << COLOR_RESET << std::endl;
}

void nonblocking(int fd)
{
    int nb = fcntl(fd, F_GETFL, 0);
    if(nb == -1)
    {
        throw std::runtime_error("Failed to get rules for user " + intToString(fd));
    }
    if(fcntl(fd, F_SETFL, nb | O_NONBLOCK) == -1)
    {
        throw std::runtime_error("Failed to set rules for user " + intToString(fd));
    }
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
    std::remove(map[fd].path.c_str());
    map.erase(fd);
}

void finishClientTask(std::map<int, ClientInfo>& map, int fd, int fdepoll)
{
    ClientInfo &client = map[fd];
    bool keep_alive = true;
    
    if (client.req.getHttpVersion() == "HTTP/1.0") {
        keep_alive = false;
        if (client.req.getHeaders().count("connection") && client.req.getHeaders().at("connection") == "keep-alive")
            keep_alive = true;
    } else {
        if (client.req.getHeaders().count("connection") && client.req.getHeaders().at("connection") == "close")
            keep_alive = false;
    }

    if (keep_alive) {
        logSuccess("Task finished. Keeping line open for user " + intToString(fd));
        std::remove(client.path.c_str()); 
        
        client.req = HttpRequest(); 
        client.headers.clear();
        client.body_path.clear();
        client.resp_read = 0;
        client.cltime = time(0);
        
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        epoll_ctl(fdepoll, EPOLL_CTL_MOD, fd, &ev);
    } else {
        logClose("Task finished. Closing line for user " + intToString(fd));
        closeClient(fd, map);
    }
}

void handleNewConnection(std::map<int, ClientInfo>& map, int fdepoll, int fd, int is_server)
{
    while(1)
    {        
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0)
        {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            else
            {
                logError("Accept issue: " + intToString(errno));
                break;
            }
        }
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &(client_addr.sin_addr), client_ip, INET_ADDRSTRLEN);
        log("New user arrived: " + std::string(client_ip) + ":" + intToString(ntohs(client_addr.sin_port)) + " (ID: " + intToString(client_fd) + ")");
        
        nonblocking(client_fd);
        struct epoll_event newcl;
        newcl.data.fd = client_fd;
        newcl.events = EPOLLIN;
        epoll_ctl(fdepoll, EPOLL_CTL_ADD, client_fd, &newcl);
        
        ClientInfo client;
        std::stringstream ss;
        ss << "/tmp/request_" << client_fd << ".txt";
        client.path = ss.str();
        client.ServerIndex = is_server;
        client.cltime = time(0);
        map[client_fd] = client;
    }
}

void setMapResponse(std::map<int, ClientInfo>& map, int fd, std::vector<Server>& servers, int fdepoll)
{
    HttpResponse response(map[fd].req, servers[map[fd].ServerIndex]);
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
    char buffer[4096] = {0};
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

void sendHeaders(std::map<int, ClientInfo>& map, int fd, ClientInfo &client)
{
    size_t remaining = client.headers.length() - client.resp_read;
    ssize_t bytes_sent = send(fd, client.headers.c_str() + client.resp_read, remaining, MSG_NOSIGNAL); 
    
    
    if (bytes_sent > 0)
    {
        client.resp_read += bytes_sent;
        client.cltime = time(0); 
    }
    else if (bytes_sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
    {
        logError("Failed to send top information (ID: " + intToString(fd) + ")");
        logClose("Line broken unexpectedly (ID: " + intToString(fd) + ")");
        closeClient(fd, map);
    }
}

void sendBodyChunk(std::map<int, ClientInfo>& map, int fd, ClientInfo &client, int fdepoll)
{
    size_t offset = client.resp_read - client.headers.length();   
    std::ifstream file(client.body_path.c_str(), std::ios::in | std::ios::binary);
    
    if (!file.is_open())
    {
        logError("Cannot find the heavy file: " + client.body_path + " (ID: " + intToString(fd) + ")");
        closeClient(fd, map);
        return;
    }

    file.seekg(offset);
    char buffer[8192]; 
    file.read(buffer, sizeof(buffer));
    std::streamsize b_send = file.gcount();

    if (b_send > 0)
    {
        ssize_t b_sent = send(fd, buffer, b_send, MSG_NOSIGNAL); 
        if (b_sent > 0)
        {
            client.resp_read += b_sent;
            client.cltime = time(0); 
        }
        else if (b_sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            logError("Failed sending piece of the heavy file (ID: " + intToString(fd) + ")");
            file.close();
            closeClient(fd, map);
        }
    }
    else 
    {
        file.close();
        finishClientTask(map, fd, fdepoll); 
    }
}

void handleClientWrite(std::map<int, ClientInfo>& map, int fd, int fdepoll)
{
    ClientInfo &client = map[fd];

    if (client.resp_read < client.headers.length())
        sendHeaders(map, fd, client);
    else if (!client.body_path.empty())
        sendBodyChunk(map, fd, client, fdepoll);
    else
    {
        finishClientTask(map, fd, fdepoll); 
    }
}

void checkTimeouts(std::map<int, ClientInfo>& map)
{
    std::map<int, ClientInfo>::iterator it = map.begin();
    while (it != map.end())
    {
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

int getServerIndex(int target_fd, std::vector<int>& ListenSockets)
{
    for (size_t j = 0; j < ListenSockets.size(); j++)
    {
        if (target_fd == ListenSockets[j])
            return j;
    }
    return -1;
}

void startConnection(std::vector<Server> &servers, std::vector<int> &ListenSockets, int fdepoll)
{
    std::map<int , ClientInfo> map;
    
    while (g_server_running) 
    {
        struct epoll_event events[12];
        int waitepoll = epoll_wait(fdepoll, events, 12, 5000);
        if (waitepoll == -1)
        {
            if (errno == EINTR) continue;
            logError("Main waiting loop failed");
            break;
        }
        
        for (int i = 0; i < waitepoll; ++i)
        {
            int current_fd = events[i].data.fd;

            if (events[i].events & EPOLLIN)
            {
                int is_server = getServerIndex(current_fd, ListenSockets);
                if (is_server >= 0)
                    handleNewConnection(map, fdepoll, current_fd, is_server);
                else
                    handleClientRead(map, fdepoll, current_fd, servers);
            }
            if ((events[i].events & EPOLLOUT) && map.find(current_fd) != map.end())
            {
                handleClientWrite(map, current_fd, fdepoll); 
            }
        }
        checkTimeouts(map);
    }
    cleanupAndExit(map, fdepoll, ListenSockets);
}

void startListenSocket(std::vector<Server> &servers, std::vector<int> &ListenSockets)
{
    size_t i;
    int fd;

    i = 0;
    int fdepoll = epoll_create(1);
    if(fdepoll == -1)
    {
        throw std::runtime_error("Failed to build main organizer");
    }
    while (i < servers.size())
    {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd == -1)
        {
            throw std::runtime_error("Failed to build entrance");
        }
        
        int opt = 1;
        if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
        {
            close(fd);
            throw std::runtime_error("Failed to configure entrance rules");
        }
        
        nonblocking(fd);
        ListenSockets.push_back(fd);
        
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = inet_addr((servers[i].gethost()).c_str());
        address.sin_port = htons(servers[i].getport());
        
        if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0)
        {
            throw std::runtime_error("Failed to attach entrance to " + servers[i].gethost() + ":" + intToString(servers[i].getport()));
        }
        
        if (listen(fd, 10) < 0)
        {
            throw std::runtime_error("Failed to listen at entrance");
        }
        
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        epoll_ctl(fdepoll, EPOLL_CTL_ADD, fd, &ev);
        
        log("Ready for users on " + servers[i].gethost() + ":" + intToString(servers[i].getport()));
        
        i++;
    }
    startConnection(servers, ListenSockets,  fdepoll);
}

int main(int ac, char **av)
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, signalHandler);
    signal(SIGQUIT, signalHandler);
    
    if (ac == 2)
    {
        std::vector<Server> servers;
        std::vector<int> ListenSockets;
        try
        {
            parsingConfigFile(av[1], servers);
            log("Settings loaded completely");
            startListenSocket(servers, ListenSockets);
        }
        catch (const std::exception &e)
        {
            // Now this will be the ONLY place that prints the critical failure message!
            logError("Critical issue: " + std::string(e.what()));
            return 1;
        }
    }
    else
    {
        std::cerr << "Usage: " << av[0] << " <config_file>\n";
        return 1;
    }
}
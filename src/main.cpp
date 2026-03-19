#include "config/Server.hpp"

class ClientInfo
{
    public:
    HttpRequest req;
    int ServerIndex;
    time_t cltime;
    
    // Non-blocking response state
    std::string response_buffer;
    bool response_ready;
    size_t bytes_sent;
    
    ClientInfo() : ServerIndex(-1), cltime(0), response_ready(false), bytes_sent(0) {}
};

void nonblocking(int fd)
{
    int nb;

    nb = fcntl(fd, F_GETFL, 0);
    if(nb == -1)
        throw std::runtime_error("Error fcntl()\n");
    if(fcntl(fd, F_SETFL, nb | O_NONBLOCK) == -1)
        throw std::runtime_error("Error fcntl()\n");
}
void closefds(std::vector<int> &ListenSockets)
{
    for (size_t i = 0; i < ListenSockets.size(); i++)
    {
        close(ListenSockets[i]);
    }
}
void startConnection(std::vector<Server> &servers, std::vector<int> &ListenSockets, int fdepoll)
{
    int i;
    std::map<int , ClientInfo> map; 
    while (1)
    {
        i = 0;
        struct epoll_event events[12];
        int waitepoll = epoll_wait(fdepoll, events, 12, 5000);
        if (waitepoll == -1)
            throw std::runtime_error("Error in EPOLL()\n");
        while (i < waitepoll)
        {
            if (events[i].events & EPOLLIN)
            {
                int is_server = -1 ;
                for (size_t j = 0; j < ListenSockets.size(); j++)
                {
                    if (events[i].data.fd == ListenSockets[j])
                    {
                        is_server = j;
                        break;
                    }
                }
                if (is_server >= 0)
                {
                    while(1)
                    {        
                        struct sockaddr_in client_addr;
                        socklen_t client_len = sizeof(client_addr);
                        int client_fd = accept(events[i].data.fd, (struct sockaddr *)&client_addr, &client_len);
                        if (client_fd < 0)
                            break;
                        nonblocking(client_fd);
                        struct epoll_event newcl;
                        newcl.data.fd = client_fd;
                        newcl.events = EPOLLIN;
                        epoll_ctl(fdepoll, EPOLL_CTL_ADD, client_fd, &newcl);
                        ClientInfo client;
                        client.ServerIndex = is_server;
                        client.cltime = time(0);
                        map[client_fd] = client;
                    }
                }
                else
                {
                    char buffer[4096] = {0};
                    ssize_t bytes_read = recv(events[i].data.fd, buffer, sizeof(buffer) - 1, 0);
                    map[events[i].data.fd].cltime = time(0);
                    if (bytes_read > 0)
                    {
                        std::string chunk(buffer, bytes_read);
                        map[events[i].data.fd].req.feed(chunk);
                        if (map[events[i].data.fd].req.isFinished() || map[events[i].data.fd].req.hasError())
                        {
                            struct epoll_event ch_ev;
                            ch_ev.data.fd = events[i].data.fd;
                            ch_ev.events = EPOLLOUT;
                            epoll_ctl(fdepoll, EPOLL_CTL_MOD, events[i].data.fd, &ch_ev);
                        }
                    }
                    else if(bytes_read == 0)
                    {
                        close(events[i].data.fd);
                        map.erase(events[i].data.fd);
                    }
                }
            }
            if (events[i].events & EPOLLOUT)
            {
                ClientInfo& client = map[events[i].data.fd];
                
                if (!client.response_ready) {
                    HttpResponse response(client.req, servers[client.ServerIndex]);
                    client.response_buffer = response.buildResponse();
                    client.response_ready = true;
                    client.bytes_sent = 0;
                }
                
                ssize_t s = send(events[i].data.fd, 
                               client.response_buffer.c_str() + client.bytes_sent, 
                               client.response_buffer.length() - client.bytes_sent, 
                               MSG_NOSIGNAL); // Prevent SIGPIPE

                if (s > 0) {
                    client.bytes_sent += s;
                }

                // Check if completely sent
                if (client.bytes_sent >= client.response_buffer.length()) {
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
                        client.req.reset();
                        client.cltime = time(0);
                        client.response_ready = false;
                        client.bytes_sent = 0;
                        client.response_buffer.clear();
                        
                        struct epoll_event ev;
                        ev.events = EPOLLIN;
                        ev.data.fd = events[i].data.fd;
                        epoll_ctl(fdepoll, EPOLL_CTL_MOD, events[i].data.fd, &ev);
                    } else {
                        close(events[i].data.fd);
                        map.erase(events[i].data.fd);
                    }
                } else if (s < 0 && (errno != EAGAIN && errno != EWOULDBLOCK)) {
                    // Fatal send error (e.g. client disconnected)
                    close(events[i].data.fd);
                    map.erase(events[i].data.fd);
                }
            }
            i++;
        }
        std::map<int, ClientInfo>::iterator it = map.begin();
        while (it != map.end())
        {
            if (time(NULL) - it->second.cltime > 10)
            {
                close(it->first); 
                map.erase(it++); 
            }
            else
                ++it;
        }
    }
    closefds(ListenSockets);
}

void startListenSocket(std::vector<Server> &servers, std::vector<int> &ListenSockets)
{
    size_t i;
    int fd;

    i = 0;
    int fdepoll = epoll_create(1);
    if(fdepoll == -1)
        throw std::runtime_error("Error epoll()\n");
    while (i < servers.size())
    {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd == -1)
            throw std::runtime_error("Can't open socket in server :" );
        nonblocking(fd);
        ListenSockets.push_back(fd);
        struct sockaddr_in address;
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = inet_addr((servers[i].gethost()).c_str());
        address.sin_port = htons(servers[i].getport());
        if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0)
            throw std::runtime_error("Can't bind port  socket in server :" );
        if (listen(fd, 10) < 0)
            throw std::runtime_error("Can't bind port  socket in server :" );
        struct epoll_event ev;
        ev.events = EPOLLIN;
        ev.data.fd = fd;
        epoll_ctl(fdepoll, EPOLL_CTL_ADD, fd, &ev);
        /*
        if (epoll_ctl(epollfd, EPOLL_CTL_ADD, listen_sock, &ev) == -1) {
               perror("epoll_ctl: listen_sock");
               exit(EXIT_FAILURE);
           }
        */
        i++;
    }
    startConnection(servers, ListenSockets,  fdepoll);
}

int main(int ac, char **av)
{
    if (ac == 2)
    {
        std::vector<Server> servers;
        std::vector<int> ListenSockets;
        try
        {
            parsingConfigFile(av[1], servers);
            startListenSocket(servers, ListenSockets);
        }
        catch (const std::exception &e)
        {
            std::cerr << "❌ Error: " << e.what() << '\n';
            return 1;
        }
    }
    else
        std::cerr << "Usage: " << av[0] << " <config_file>\n";
}
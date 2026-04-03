#ifndef SERVER_HPP
#define SERVER_HPP

#include "../webserver.hpp"

class Location;
class Server
{
    private:
        std::string              host;
        std::string              root;
        std::string              serverName;
        std::map<int, std::string> errorPages;
        int                      port;
        unsigned long            max_body;
        std::vector<std::string> index;
        std::vector<Location>    location;
    public:
        Server();
        int&                      getport();
        std::string&              gethost();
        std::string&              getservername();
        std::string&              getroot();
        unsigned long&            getmaxBody();
        std::vector<std::string>& getindex();
        std::vector<Location>&    getlocation();
        std::map<int, std::string>& geterrorpages();
        void                      parsPort(std::vector<std::string> &token, size_t &i, std::vector<Server> &servers);
        void                      parsHost(std::vector<std::string> &token, size_t &i);
        void                      parsServerName(std::vector<std::string> &token, size_t &i);
        void                      parsRoot(std::vector<std::string> &token, size_t &i);
        void                      parsErrorPage(std::vector<std::string> &token, size_t &i);
        void                      parsMaxBody(std::vector<std::string> &token, size_t &i);
        void                      parsIndex(std::vector<std::string> &token, size_t &i);
        void                      parsLocation(std::vector<std::string> &token, size_t &i);
};

#endif

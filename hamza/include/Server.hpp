#ifndef SERVER_HPP
#define SERVER_HPP

#include <iostream>
#include <string>
#include <vector>
#include <map>
#include "Location.hpp"

class Server {
private:
    std::string              _serverName;
    int                      _port;
    std::vector<Location>    _locations;
    std::map<int, std::string> _errorPages;

public:
    Server();

    // Getters
    std::string              getServerName() const;
    int                      getPort()       const;
    const std::vector<Location>& getLocations() const;
    std::string              getErrorPage(int code) const;

    // Setters (used by Config parser)
    void setServerName(const std::string& name);
    void setPort(int port);
    void addLocation(const Location& loc);
    void setErrorPage(int code, const std::string& path);
};

#endif
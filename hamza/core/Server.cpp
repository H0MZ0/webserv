#include "../include/Server.hpp"

Server::Server()
    : _serverName("localhost"),
      _port(8080) {}

// --- Getters ---

std::string Server::getServerName() const {
    return _serverName;
}

int Server::getPort() const {
    return _port;
}

const std::vector<Location>& Server::getLocations() const {
    return _locations;
}

std::string Server::getErrorPage(int code) const {
    std::map<int, std::string>::const_iterator it = _errorPages.find(code);
    if (it != _errorPages.end())
        return it->second;
    return "";
}

// --- Setters ---

void Server::setServerName(const std::string& name) {
    _serverName = name;
}

void Server::setPort(int port) {
    _port = port;
}

void Server::addLocation(const Location& loc) {
    _locations.push_back(loc);
}

void Server::setErrorPage(int code, const std::string& path) {
    _errorPages[code] = path;
}

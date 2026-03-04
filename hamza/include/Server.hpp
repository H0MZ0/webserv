#ifndef SERVER_HPP
#define SERVER_HPP

#include "Location.hpp"
#include <string>
#include <vector>
#include <map>

class Server {
    private:
        std::string              _serverName;
        std::string              _host;
        int                      _port;
        std::string              _root;
        std::vector<std::string> _indexFiles;
        size_t                   _clientMaxBodySize;
        std::map<int, std::string> _errorPages;
        std::vector<Location>    _locations;

    public:
        Server()
            : _serverName("localhost"),
              _host("0.0.0.0"),
              _port(8080),
              _root("/var/www/html"),
              _clientMaxBodySize(1048576) {}

        // Getters
        std::string              getServerName()        const { return _serverName; }
        std::string              getHost()              const { return _host; }
        int                      getPort()              const { return _port; }
        std::string              getRoot()              const { return _root; }
        std::vector<std::string> getIndexFiles()        const { return _indexFiles; }
        size_t                   getClientMaxBodySize() const { return _clientMaxBodySize; }
        std::map<int, std::string> getErrorPages()      const { return _errorPages; }
        std::vector<Location>    getLocations()         const { return _locations; }
        std::string getErrorPage(int code) const {
            std::map<int, std::string>::const_iterator it = _errorPages.find(code);
            return it != _errorPages.end() ? it->second : "";
        }

        // Setters
        void setServerName(const std::string& name)  { _serverName = name; }
        void setHost(const std::string& host)         { _host = host; }
        void setPort(int port)                        { _port = port; }
        void setRoot(const std::string& root)         { _root = root; }
        void addIndexFile(const std::string& f)       { _indexFiles.push_back(f); }
        void setClientMaxBodySize(size_t sz)          { _clientMaxBodySize = sz; }
        void setErrorPage(int code, const std::string& path) { _errorPages[code] = path; }
        void addLocation(const Location& loc)         { _locations.push_back(loc); }

        Location getMatchingLocation(const std::string& uri) const;
};


#endif

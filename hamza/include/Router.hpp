#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "Request.hpp"
#include "Response.hpp"
#include "Server.hpp"
#include "CGI.hpp"
#include "Location.hpp"
#include "Session.hpp"

#include <sys/stat.h>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>

class Router {
private:
    const Server&   _server;
    // Location list comes from Server or Config

public:
    Router(const Server& server);
    Response handleRequest(const Request& req);

private:
    const Location* _matchLocation(const std::string& uri) const;
    bool            _isCGI(const std::string& uri, const Location& loc) const;
    std::string     _getInterpreter(const std::string& scriptPath, const Location& loc) const;
    Response        _handleCGI(const Request& req, const Location& loc) const;
    Response        _handleStaticFile(const Request& req, const Location& loc) const;
    Response        _handleDirectory(const Request& req, const Location& loc, const std::string& fsPath) const;
    Response        _handleRedirect(const Location& loc) const;
    Response        _errorResponse(int code, const Server& srv) const;
    bool            _isMethodAllowed(const std::string& method, const Location& loc) const;
    std::string     _buildFilesystemPath(const std::string& uri, const Location& loc) const;
    std::string     _getMimeType(const std::string& path) const;
};

#endif
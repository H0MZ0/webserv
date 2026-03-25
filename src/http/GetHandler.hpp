#ifndef GETHANDLER_HPP
#define GETHANDLER_HPP

#include <string>
#include <vector>
#include "HttpRequest.hpp"
#include "../config/Server.hpp"
#include "../config/Location.hpp"

class GetHandler {
private:
    HttpRequest& _request;
    Server& _server;
    Location* _location;
    int& _statusCode;
    std::string& _body;
    std::string& _contentType;
    
    std::string _buildFullPath();
    bool _isCgiFile(const std::string& path);
    std::string _generateAutoindex(const std::string& directoryPath);
    bool _isMethodAllowed(const std::string& method);
    void _setContentLength();
    void _setContentType(const std::string& path);

public:
    
    GetHandler(HttpRequest& req, Server& srv, Location* loc, 
               int& statusCode, std::string& body, std::string& contentType);
    
    
    void handle();
};

#endif

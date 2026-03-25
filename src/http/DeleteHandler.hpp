#ifndef DELETEHANDLER_HPP
#define DELETEHANDLER_HPP

#include <string>
#include "HttpRequest.hpp"
#include "../config/Server.hpp"
#include "../config/Location.hpp"

class DeleteHandler {
private:
    HttpRequest& _request;
    Server& _server;
    Location* _location;
    int& _statusCode;
    std::string& _body;
    
    std::string _buildFullPath();
    bool _isMethodAllowed(const std::string& method);

public:
    /**
     * Constructor initializing the handler with request and response data
     */
    DeleteHandler(HttpRequest& req, Server& srv, Location* loc,
                  int& statusCode, std::string& body);
    
    /**
     * Process DELETE request
     */
    void handle();
};

#endif

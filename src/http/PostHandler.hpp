#ifndef POSTHANDLER_HPP
#define POSTHANDLER_HPP

#include <string>
#include "HttpRequest.hpp"
#include "../config/Server.hpp"
#include "../config/Location.hpp"

class PostHandler {
private:
    HttpRequest& _request;
    Server& _server;
    Location* _location;
    int& _statusCode;
    std::string& _body;
    std::string& _contentType;
    
    bool _isCgiFile(const std::string& path);
    std::string _getUploadDirectory();
    void _setContentLength();

public:
    /**
     * Constructor initializing the handler with request and response data
     */
    PostHandler(HttpRequest& req, Server& srv, Location* loc,
                int& statusCode, std::string& body, std::string& contentType);
    
    /**
     * Process POST request (file upload or CGI)
     */
    void handle();
};

#endif

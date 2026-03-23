#ifndef HTTPRESPONSE_HPP
#define HTTPRESPONSE_HPP

#include <string>
#include <map>
#include <vector>
#include <iostream>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h> 
#include <stdlib.h>
#include <time.h>

#include "HttpRequest.hpp"
#include "../config/Server.hpp"
#include "../config/Location.hpp"

class Server;
class Location;

class HttpResponse 
{
    private:
        std::string _httpversion;
        HttpRequest _request;
        Server&     _server;   
        Location* _location;  
        int         _statusCode;
        std::string _reasonPhrase;
        std::string _body;
        std::map<std::string, std::string> _headers;
        std::map<int, std::string>         _statusMap;
        std::string _contentType;
        std::string _contentLength;

        bool        _isMethodAllowed(const std::string& method);
        void        _loadErrorPage();                             
        std::string _generateAutoindex(const std::string& path); 
        std::string _buildFullPath();
        void        _matchLocation();                           
        bool        _isCgiFile(const std::string& path);

    public:
        HttpResponse(HttpRequest req, Server& srv);
        
        void sethttpversion(std::string httpversion);
        void setreasonPhrase();
        void fill_statusmap();
        void setContentType(const std::string& path);
        void setContentLength(size_t value);
        
        void readfile(std::string& path);
        void handleGet();    
        void handlePost();   
        void handleDelete(); 

        std::string buildResponse();
        std::string generateFinalResponse();
};

#endif
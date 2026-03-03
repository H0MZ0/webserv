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
#include "meryem/Server.hpp"
#include "meryem/Location.hpp"

class Server;
class Location;

class HttpResponse 
{
    private:
        std::string _httpversion;
        int         _statusCode;
        HttpRequest _request;
        std::string _reasonPhrase;
        std::string _body;
        std::map<std::string, std::string> _headers;
        std::map<int, std::string>         _statusMap;
        std::string _contentType;
        std::string _contentLength;
        Server&     _server;   
        Location* _location;  

        bool        _isMethodAllowed(const std::string& method);
        void        _loadErrorPage();                             
        std::string _generateAutoindex(const std::string& path); 
        std::string _buildFullPath();
        void        _matchLocation();                           

    public:
        HttpResponse(HttpRequest req, Server& srv);
        
        void setHeader(const std::string& key, const std::string& value);
        void sethttpversion(std::string httpversion);
        void setreasonPhrase();
        void setStatuCode(int code);
        void setBody(const std::string& body);
        void fill_statusmap();
        void setContentType(const std::string& path);
        void setContentLength(int value);
        
        int  map_uri(std::string &path, struct stat *buf);
        void readfile(const std::string& path);
        bool isCgiRequest(const std::string& path);
        
        void handleGet();    
        void handlePost();   
        void handleDelete(); 
        void executeCgi(const std::string& path); 

        std::string buildResponse();
        std::string generateFinalResponse();
};

#endif
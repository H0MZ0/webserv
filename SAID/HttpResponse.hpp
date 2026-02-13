#ifndef HTTPRESPONSE_HPP
#define HTTPRESPONSE_HPP

#include <string>
#include "HttpRequest.hpp"
#include <sys/stat.h>
#include <fstream>
#include <unistd.h>
#include <limits.h> 
#include <stdlib.h> 

class HttpResponse 
{
    private:
        std::string _httpversion;
        int _statusCode;
        HttpRequest _request;
        std::string _reasonPhrase;
        std::string _body;
        std::map<std::string, std::string> _headers;
        std::map<int , std::string> _statusMap;
        std::string _contentType;
        std::string _contentLength;
    public:
        HttpResponse();
        HttpResponse(HttpRequest res);
        void setHeader(const std::string& key, const std::string& value);
        void sethttpversion(std::string httpversion);
        void setreasonPhrase();
        void setStatuCode(int code);
        void setBody(const std::string& body);
        std::string buildResponse();
        void fill_statusmap();
        void setContentType(std::string path);
        void setContentLength(int value);
        int  map_uri(std::string &path, struct stat *buf);
        void readfile(std::string& path);
        bool isCgiRequest(const std::string& path);
        void handelpost(std::string& path);
        void handleGet();
        void handlePost();
        void handleDelete();
        std::string generateFinalResponse();
        void executeCgi(const std::string& path);

};
#endif
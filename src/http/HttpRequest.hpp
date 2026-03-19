#ifndef HTTPREQUEST_HPP
#define HTTPREQUEST_HPP

#include <iostream>
#include <string>
#include <map>
#include <sstream>
#include <cstdlib>
#include <algorithm> 
#include <ctime>
#include <fcntl.h>

class HttpRequest {
    private :
        std::string _internalbuffer;
        std::string _method, _uri, _httpversion, _body;
        std::map<std::string, std::string> _headers;
        size_t      _contentLength;
        int         _statusCode; 

        enum State { REQUEST_LINE, HEADERS, BODY, CHUNK_SIZE, CHUNK_DATA, DONE, ERROR } _state;
        size_t      _currentChunkSize;

        static const size_t MAX_HEADER_SIZE = 8192; // 8KB
        static const size_t MAX_BODY_SIZE = 10485760; // 10MB ً

        void _parse();
        void _handleRequestLine(const std::string& line);
        void _handleHeader(const std::string& line);
        std::string _decodePercent(std::string uri); //  URI

    public :
        HttpRequest() : _contentLength(0), _statusCode(200), _state(REQUEST_LINE), _currentChunkSize(0) {}
        bool feed(const std::string &data); 
        void reset();
        
        const std::string& getMethod() const { return _method; }
        const std::string& getUri() const { return _uri; };
        int getStatusCode() const { return _statusCode; };
        const std::string& getHttpVersion() const { return _httpversion; };
        const std::map<std::string, std::string>& getHeaders() const { return _headers; };
        const std::string& getBody() const { return _body; };
        bool isFinished() const { return _state == DONE; };
        bool hasError() const { return _state == ERROR; };
        size_t getContentLength() const { return _contentLength; };
};

#endif
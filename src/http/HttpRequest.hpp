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
#include <fstream>   // needed for std::ofstream body streaming
#include <cstdio>    // needed for std::remove / std::rename

class Server;

class HttpRequest {
    private :
        Server* _serverConfig;
        std::string _internalbuffer;
        std::string _method, _uri, _httpversion, _body;
        std::string _path, _queryString;
        std::map<std::string, std::string> _headers;
        size_t      _contentLength;
        size_t      _bodyBytesWritten;   // tracks payload bytes written to disk
        int         _statusCode;
        bool        _chunked;

        std::string   _bodyFilePath;     // path of the temp file on disk
        std::ofstream _bodyFile;         // open only while receiving the body

        bool        _isMultipart;
        std::string _multipartBoundary;  // the raw boundary value (without --)
        std::string _uploadFilename;     // filename extracted from multipart headers
        size_t      _bodyDataLength;     // pure payload bytes to write (excludes envelope)
        size_t      _epilogueLength;     // bytes of closing boundary to skip

        enum State {
            REQUEST_LINE, HEADERS, WAITING_FOR_CONFIG, MULTIPART_HEADER,
            BODY, CHUNKED_BODY, DONE, ERROR
        } _state;

        static const size_t MAX_HEADER_SIZE = 8192; // 8KB

        void _parse();
        void _handleRequestLine(const std::string& line);
        void _handleHeader(const std::string& line);
        void _prepareBodySetup();
        void _parseChunkedBody();
        void _parseMultipartHeader();
        bool _openBodyFile();           // opens .tmp_body_<ptr>.bin in upload dir
        void _abortBodyFile();          // closes + removes the temp file
        std::string _getUploadDir() const;
        std::string _decodePercent(std::string uri);
        size_t _getMaxBodySize() const;

    public :
        HttpRequest()
            : _serverConfig(NULL), _contentLength(0), _bodyBytesWritten(0),
              _statusCode(200), _chunked(false), _isMultipart(false),
              _bodyDataLength(0), _epilogueLength(0), _state(REQUEST_LINE) {}

        HttpRequest(const HttpRequest& other);
        HttpRequest& operator=(const HttpRequest& other);

        // Destructor: ensure the temp file is cleaned up if parsing fails mid-way
        ~HttpRequest() { _abortBodyFile(); }

        bool feed(const std::string &data); 
        
        void setServerConfig(Server* server);

        const std::string& getMethod()         const { return _method; }
        const std::string& getUri()            const { return _uri; }
        const std::string& getPath()           const { return _path; }
        const std::string& getQueryString()    const { return _queryString; }
        int   getStatusCode()                  const { return _statusCode; }
        void  setStatusCode(int code)                { _statusCode = code; }
        const std::string& getHttpVersion()    const { return _httpversion; }
        const std::map<std::string, std::string>& getHeaders() const { return _headers; }
        const std::string& getBody()           const { return _body; }
        const std::string& getBodyFilePath()   const { return _bodyFilePath; }
        const std::string& getUploadFilename() const { return _uploadFilename; }
        bool  isFinished()                     const { return _state == DONE; }
        bool  hasError()                       const { return _state == ERROR; }
        void  setError()                             { _state = ERROR; }
        size_t getContentLength()              const { return _contentLength; }
        void setHeader(const std::string& key, const std::string& value);
        bool headercomplete()                    const{return _state == WAITING_FOR_CONFIG || _state == BODY ||  _state == CHUNKED_BODY
                                                        || _state == DONE || _state == ERROR
                                                        || _state == MULTIPART_HEADER; }
};

std::string toLower(std::string s);

#endif
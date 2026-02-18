#ifndef REQUEST_HPP
#define REQUEST_HPP


#include <iostream>
#include <string>
#include <map>
#include <vector>


class Request {
    private:
        std::string _method;
        std::string _query;
        std::string _scriptPath;
        std::string _body;
        std::string _contentType;
        std::string _clientIP;
        std::string _pathInfo;
        std::map<std::string, std::string> _headers;

    public:
        std::string getMethod()      const { return _method; }
        std::string getQuery()       const { return _query; }
        std::string getScriptPath()  const { return _scriptPath; }
        std::string getBody()        const { return _body; }
        std::string getContentType() const { return _contentType; }
        std::string getClientIP()    const { return _clientIP; }
        std::string getPathInfo()    const { return _pathInfo; }
        const std::map<std::string, std::string>& getHeaders() const { return _headers; }

        void setMethod(const std::string& method)           { _method = method; }
        void setQuery(const std::string& query)             { _query = query; }
        void setScriptPath(const std::string& scriptPath)   { _scriptPath = scriptPath; }
        void setBody(const std::string& body)               { _body = body; }
        void setContentType(const std::string& ct)          { _contentType = ct; }
        void setClientIP(const std::string& ip)             { _clientIP = ip; }
        void setPathInfo(const std::string& pi)             { _pathInfo = pi; }
        void setHeader(const std::string& key, const std::string& val) { _headers[key] = val; }

};

#endif
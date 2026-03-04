#ifndef REQUEST_HPP
#define REQUEST_HPP


#include <iostream>
#include <string>
#include <map>
#include <vector>


class Request {
    private:
        std::string _method;
        std::string _uri;
        std::string _httpVersion;
        std::string _query;
        std::string _scriptPath;
        std::string _pathInfo;
        std::string _body;
        std::string _remoteAddr;
        std::map<std::string,std::string> _headers;

    public:
        // Getters
        std::string getMethod()      const { return _method; }
        std::string getUri()         const { return _uri; }
        std::string getHttpVersion() const { return _httpVersion; }
        std::string getQuery()       const { return _query; }
        std::string getScriptPath()  const { return _scriptPath; }
        std::string getPathInfo()    const { return _pathInfo; }
        std::string getBody()        const { return _body; }
        std::string getRemoteAddr()  const { return _remoteAddr; }
        std::string getHeader(const std::string& key) const {
            // Headers must be stored with lowercase keys for case-insensitive lookup
            std::map<std::string,std::string>::const_iterator it = _headers.find(key);
            return it != _headers.end() ? it->second : "";
        }

        // Setters
        void setMethod(const std::string& method)        { _method       = method; }
        void setUri(const std::string& uri)              { _uri          = uri; }
        void setHttpVersion(const std::string& version)  { _httpVersion  = version; }
        void setQuery(const std::string& query)          { _query        = query; }
        void setScriptPath(const std::string& path)      { _scriptPath   = path; }
        void setPathInfo(const std::string& pathInfo)    { _pathInfo     = pathInfo; }
        void setBody(const std::string& body)            { _body         = body; }
        void setRemoteAddr(const std::string& addr)      { _remoteAddr   = addr; }
        // Key must be normalized to lowercase before calling
        void setHeader(const std::string& key, const std::string& value) {
            _headers[key] = value;
        }
};

#endif

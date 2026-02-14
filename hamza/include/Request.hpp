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

    public:
        std::string getMethod() const { return _method; }
        std::string getQuery() const { return _query; }
        std::string getScriptPath() const { return _scriptPath; }
        void setMethod(const std::string& method) { _method = method; }
        void setQuery(const std::string& query) { _query = query; }
        void setScriptPath(const std::string& scriptPath) { _scriptPath = scriptPath; }

};

#endif
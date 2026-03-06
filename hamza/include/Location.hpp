#ifndef LOCATION_HPP
#define LOCATION_HPP


#include <iostream>
#include <string>
#include <vector>
#include <map>

class Location {
    private:
        std::string              _path;
        std::string              _root;
        std::string              _redirect;
        int                      _redirectCode;
        std::vector<std::string> _indexFiles;
        std::vector<std::string> _allowedMethods;
        std::map<std::string, std::string> _cgiExtensions;
        bool                     _autoIndex;
        bool                     _uploadEnabled;
        std::string              _uploadDir;
        size_t                   _clientMaxBodySize;

    public:
        Location()
            : _path("/"),
              _root("/var/www/html"),
              _redirectCode(0),
              _autoIndex(false),
              _uploadEnabled(false),
              _clientMaxBodySize(1048576) {
            _allowedMethods.push_back("GET");
        }

        // Getters
        std::string              getPath()              const       { return _path; }
        std::string              getRoot()              const       { return _root; }
        std::string              getRedirect()          const       { return _redirect; }
        int                      getRedirectCode()      const       { return _redirectCode; }
        std::vector<std::string> getIndexFiles()        const       { return _indexFiles; }
        std::vector<std::string> getAllowedMethods()    const       { return _allowedMethods; }
        std::map<std::string, std::string> getCgiExtensions() const { return _cgiExtensions; }
        bool                     isAutoIndexEnabled()   const       { return _autoIndex; }
        bool                     isUploadEnabled()      const       { return _uploadEnabled; }
        std::string              getUploadDir()         const       { return _uploadDir; }
        size_t                   getClientMaxBodySize() const       { return _clientMaxBodySize; }
        std::string              getCgiInterpreter(const std::string& ext) const {
            std::map<std::string, std::string>::const_iterator it = _cgiExtensions.find(ext);
            return it != _cgiExtensions.end() ? it->second : "";
        }

        // Setters
        void setPath(const std::string& p)            { _path = p; }
        void setRoot(const std::string& r)            { _root = r; }
        void setRedirect(int code, const std::string& target) {
            _redirectCode = code;
            _redirect     = target;
        }
        void addIndexFile(const std::string& f)       { _indexFiles.push_back(f); }
        void setAllowedMethods(const std::vector<std::string>& m) { _allowedMethods = m; }
        void addAllowedMethod(const std::string& m)   { _allowedMethods.push_back(m); }
        void addCgiExtension(const std::string& ext, const std::string& interp) {
            _cgiExtensions[ext] = interp;
        }
        void setAutoIndex(bool v)                     { _autoIndex = v; }
        void setUploadEnabled(bool v)                 { _uploadEnabled = v; }
        void setUploadDir(const std::string& d)       { _uploadDir = d; }
        void setClientMaxBodySize(size_t sz)          { _clientMaxBodySize = sz; }
};

#endif

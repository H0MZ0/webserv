#ifndef LOCATION_HPP
#define LOCATION_HPP

#include <iostream>
#include <string>
#include <vector>
#include <map>

class Location {
private:
    std::string              _path;             // URI prefix: "/cgi-bin/"
    std::string              _root;             // Filesystem root: "/var/www/html"
    std::vector<std::string> _indexFiles;       // ["index.html", "index.php"]
    std::vector<std::string> _allowedMethods;   // ["GET", "POST"]
    bool                     _autoIndex;        // Directory listing on/off
    bool                     _hasRedirect;
    int                      _redirectCode;     // 301, 302, 307
    std::string              _redirectUrl;
    std::map<std::string, std::string> _cgiInterpreters; // ".py" -> "/usr/bin/python3"
    std::string              _uploadDir;
    size_t                   _maxBodySize;
    std::map<int, std::string> _errorPages;    // 404 -> "/custom404.html"

public:
    Location();

    // Getters
    std::string              getPath()           const;
    std::string              getRoot()           const;
    std::vector<std::string> getIndexFiles()     const;
    std::vector<std::string> getAllowedMethods() const;
    bool                     isAutoIndexEnabled()const;
    bool                     hasRedirect()       const;
    int                      getRedirectCode()   const;
    std::string              getRedirectUrl()    const;
    std::string              getCgiPath(const std::string& ext) const;
    std::string              getUploadDir()      const;
    size_t                   getMaxBodySize()    const;
    std::string              getErrorPage(int code) const;

    // Setters (used by Config parser)
    void setPath(const std::string& path);
    void setRoot(const std::string& root);
    void addIndexFile(const std::string& file);
    void addAllowedMethod(const std::string& method);
    void setAutoIndex(bool enabled);
    void setRedirect(int code, const std::string& url);
    void setCgiPath(const std::string& ext, const std::string& interpreter);
    void setUploadDir(const std::string& dir);
    void setMaxBodySize(size_t size);
    void setErrorPage(int code, const std::string& path);
};

#endif

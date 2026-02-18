#include "../include/Location.hpp"

Location::Location()
    : _path("/"),
      _root("/var/www/html"),
      _autoIndex(false),
      _hasRedirect(false),
      _redirectCode(0),
      _maxBodySize(1048576) {}

// --- Getters ---

std::string Location::getPath() const {
    return _path;
}

std::string Location::getRoot() const {
    return _root;
}

std::vector<std::string> Location::getIndexFiles() const {
    return _indexFiles;
}

std::vector<std::string> Location::getAllowedMethods() const {
    return _allowedMethods;
}

bool Location::isAutoIndexEnabled() const {
    return _autoIndex;
}

bool Location::hasRedirect() const {
    return _hasRedirect;
}

int Location::getRedirectCode() const {
    return _redirectCode;
}

std::string Location::getRedirectUrl() const {
    return _redirectUrl;
}

std::string Location::getCgiPath(const std::string& ext) const {
    std::map<std::string, std::string>::const_iterator it = _cgiInterpreters.find(ext);
    if (it != _cgiInterpreters.end())
        return it->second;
    // Default interpreter fallback
    if (ext == ".py")  return "/usr/bin/python3";
    if (ext == ".php") return "/usr/bin/php-cgi";
    if (ext == ".pl")  return "/usr/bin/perl";
    if (ext == ".sh")  return "/bin/bash";
    return "";
}

std::string Location::getUploadDir() const {
    return _uploadDir;
}

size_t Location::getMaxBodySize() const {
    return _maxBodySize;
}

std::string Location::getErrorPage(int code) const {
    std::map<int, std::string>::const_iterator it = _errorPages.find(code);
    if (it != _errorPages.end())
        return it->second;
    return "";
}

// --- Setters ---

void Location::setPath(const std::string& path) {
    _path = path;
}

void Location::setRoot(const std::string& root) {
    _root = root;
}

void Location::addIndexFile(const std::string& file) {
    _indexFiles.push_back(file);
}

void Location::addAllowedMethod(const std::string& method) {
    _allowedMethods.push_back(method);
}

void Location::setAutoIndex(bool enabled) {
    _autoIndex = enabled;
}

void Location::setRedirect(int code, const std::string& url) {
    _hasRedirect = true;
    _redirectCode = code;
    _redirectUrl  = url;
}

void Location::setCgiPath(const std::string& ext, const std::string& interpreter) {
    _cgiInterpreters[ext] = interpreter;
}

void Location::setUploadDir(const std::string& dir) {
    _uploadDir = dir;
}

void Location::setMaxBodySize(size_t size) {
    _maxBodySize = size;
}

void Location::setErrorPage(int code, const std::string& path) {
    _errorPages[code] = path;
}

#include "DeleteHandler.hpp"
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>

DeleteHandler::DeleteHandler(HttpRequest& req, Server& srv, Location* loc,
                             int& statusCode, std::string& body)
    : _request(req), _server(srv), _location(loc),
      _statusCode(statusCode), _body(body)
{
}

std::string DeleteHandler::_buildFullPath()
{
    std::string root = _server.getroot();
    std::string path = _request.getPath();
    
    if (!root.empty() && root[root.length() - 1] == '/')
        root = root.substr(0, root.length() - 1);

    return root + path;
}

bool DeleteHandler::_isMethodAllowed(const std::string& method)
{
    if (_location == NULL)
        return true;

    std::vector<std::string> allowed = _location->getallowmethods();
    for (size_t i = 0; i < allowed.size(); ++i) {
        if (allowed[i] == method)
            return true;
    }
    return allowed.empty();  // Allow if no restrictions
}

void DeleteHandler::handle()
{
    std::string fullPath = _buildFullPath();
    struct stat fileInfo;

    // Check if file exists
    if (stat(fullPath.c_str(), &fileInfo) != 0) {
        _statusCode = 404;  // Not Found
        return;
    }

    // Prevent directory deletion
    if (S_ISDIR(fileInfo.st_mode)) {
        _statusCode = 403;  // Forbidden
        return;
    }

    // Attempt to delete the file
    if (std::remove(fullPath.c_str()) == 0) {
        _statusCode = 204;  // No Content
        _body = "";
    }
    else {
        _statusCode = 500;  // Internal Server Error
    }
}

#include "PostHandler.hpp"
#include <fstream>
#include <sstream>

PostHandler::PostHandler(HttpRequest& req, Server& srv, Location* loc,
                         int& statusCode, std::string& body, std::string& contentType)
    : _request(req), _server(srv), _location(loc),
      _statusCode(statusCode), _body(body), _contentType(contentType)
{
}

bool PostHandler::_isCgiFile(const std::string& path)
{
    if (_location == NULL || _location->getcgipass().empty())
        return false;

    std::string cgiPass = _location->getcgipass();
    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos)
        return false;

    std::string ext = path.substr(pos);
    return cgiPass.find(ext) != std::string::npos;
}

std::string PostHandler::_getUploadDirectory()
{
    if (_location != NULL && !_location->getuploadstore().empty())
        return _location->getuploadstore();
    
    std::string uploadDir = _server.getroot();
    if (!uploadDir.empty() && uploadDir[uploadDir.length() - 1] != '/')
        uploadDir += "/";
    uploadDir += "uploads";
    return uploadDir;
}

void PostHandler::_setContentLength()
{
    // Set in response generation
}

void PostHandler::handle()
{
    // Check CGI
    if (_location != NULL && !_location->getcgipass().empty()) {
        if (_isCgiFile(_request.getPath())) {
            // CGI handling would go here
            return;
        }
    }

    // Check body size limit
    if (_request.getBody().length() > _server.getmaxBody()) {
        _statusCode = 413;  // Payload Too Large
        return;
    }

    // Get upload directory
    std::string uploadDir = _getUploadDirectory();

    // Extract filename from URI
    std::string fileName = _request.getPath().substr(_request.getPath().find_last_of("/") + 1);
    if (fileName.empty())
        fileName = "upload";

    std::string fullPath = uploadDir + "/" + fileName;

    // Open file for writing in binary mode
    std::ofstream file(fullPath.c_str(), std::ios::out | std::ios::binary);
    if (!file.is_open()) {
        _statusCode = 500;  // Internal Server Error
        return;
    }

    // Write binary data from request body
    file.write(_request.getBody().c_str(), _request.getBody().length());
    file.close();

    // Success response
    _statusCode = 201;  // Created
    _body = "<html><body><h1>File Created Successfully!</h1>";
    
    // Convert file size to string (C++98 compatible)
    std::stringstream ss;
    ss << _request.getBody().length();
    _body += "<p>Uploaded " + fileName + " (" + ss.str() + " bytes)</p>";
    
    _body += "</body></html>";
    _contentType = "text/html";
}

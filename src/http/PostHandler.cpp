#include "PostHandler.hpp"
#include "../cgi/CGI.hpp"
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

    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos)
        return false;

    std::string ext = path.substr(pos);
    std::map<std::string, std::string> cgiPass = _location->getcgipass();
    return cgiPass.find(ext) != cgiPass.end();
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
            CGI cgi;
            cgi.setScriptPath(_request.getPath());
            
            size_t pos = _request.getPath().find_last_of(".");
            std::string ext = (pos != std::string::npos) ? _request.getPath().substr(pos) : "";
            std::map<std::string, std::string> cgiPass = _location->getcgipass();
            std::map<std::string, std::string>::iterator it = cgiPass.find(ext);
            if (it != cgiPass.end()) {
                cgi.setInterpreter(it->second);
            }
            
            cgi.buildEnvironment(_request, _server, *_location);
            cgi.setRequestBody(_request.getBody());
            
            if (cgi.startCGI()) {
                cgi.parseOutput();
                _body = cgi.getOutput();
                _statusCode = 200;
                _contentType = "text/html";
            } else {
                _statusCode = 500;
            }
            return;
        } else {
            // Location has cgi_pass configured, but this file doesn't match any CGI extension
            // POST is only allowed for CGI files in this location
            _statusCode = 405;  // Method Not Allowed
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

    std::string fileData = _request.getBody();

    // Parse multipart/form-data
    std::map<std::string, std::string> headers = _request.getHeaders();
    std::map<std::string, std::string>::const_iterator it = headers.find("content-type");
    if (it != headers.end() && it->second.find("multipart/form-data") != std::string::npos) {
        size_t bPos = it->second.find("boundary=");
        if (bPos != std::string::npos) {
            std::string boundary = "--" + it->second.substr(bPos + 9);
            size_t startBoundary = fileData.find(boundary);
            if (startBoundary != std::string::npos) {
                size_t headerEnd = fileData.find("\r\n\r\n", startBoundary);
                if (headerEnd != std::string::npos) {
                    std::string partHeaders = fileData.substr(startBoundary, headerEnd - startBoundary);
                    
                    // Extract real filename from part headers
                    size_t fnPos = partHeaders.find("filename=\"");
                    if (fnPos != std::string::npos) {
                        size_t fnEnd = partHeaders.find("\"", fnPos + 10);
                        if (fnEnd != std::string::npos) {
                            fileName = partHeaders.substr(fnPos + 10, fnEnd - fnPos - 10);
                        }
                    }

                    // Extract the pure binary data chunk
                    size_t dataStart = headerEnd + 4;
                    // Find the end boundary to trim trailing data
                    size_t dataEnd = fileData.find("\r\n" + boundary, dataStart);
                    if (dataEnd != std::string::npos) {
                        fileData = fileData.substr(dataStart, dataEnd - dataStart);
                    }
                }
            }
        }
    }

    std::string fullPath = uploadDir + "/" + fileName;

    // Open file for writing in binary mode
    std::ofstream file(fullPath.c_str(), std::ios::out | std::ios::binary);
    if (!file.is_open()) {
        _statusCode = 500;  // Internal Server Error
        return;
    }

    // Write binary data
    file.write(fileData.c_str(), fileData.length());
    file.close();

    // Success response
    _statusCode = 201;  // Created
    _body = "<html><body><h1>File Created Successfully!</h1>";
    
    // Convert file size to string (C++98 compatible)
    std::stringstream ss;
    ss << fileData.length();
    _body += "<p>Uploaded " + fileName + " (" + ss.str() + " bytes)</p>";
    
    _body += "</body></html>";
    _contentType = "text/html";
}

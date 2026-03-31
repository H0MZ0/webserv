#include "GetHandler.hpp"
#include "FileUtils.hpp"
#include "../cgi/CGI.hpp"
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

GetHandler::GetHandler(HttpRequest& req, Server& srv, Location* loc,
                       int& statusCode, std::string& body, std::string& contentType)
    : _request(req), _server(srv), _location(loc), 
      _statusCode(statusCode), _body(body), _contentType(contentType)
{
}

std::string GetHandler::_buildFullPath()
{
    std::string root = _server.getroot();
    std::string path = _request.getPath();
    
    if (!root.empty() && root[root.length() - 1] == '/')
        root = root.substr(0, root.length() - 1);

    return root + path;
}

bool GetHandler::_isCgiFile(const std::string& path)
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

static std::string escapeHtml(const std::string& s) 
{
    std::string result;
    for (size_t i = 0; i < s.length(); ++i) 
    {
        switch (s[i]) 
        {
            case '<': result += "&lt;"; break;
            case '>': result += "&gt;"; break;
            case '&': result += "&amp;"; break;
            case '"': result += "&quot;"; break;
            case '\'': result += "&#39;"; break;
            default: result += s[i];
        }
    }
    return result;
}

std::string GetHandler::_generateAutoindex(const std::string& directoryPath)
{
    DIR* dir = opendir(directoryPath.c_str());
    if (!dir)
        return "";

    std::string html = "<html><head><title>Index of</title></head><body>";
    html += "<h1>Index of " + escapeHtml(_request.getPath()) + "</h1>";
    html += "<ul>";

    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) 
    {
        std::string name = entry->d_name;
        
        if (name == "." || name == "..")
            continue;

        html += "<li><a href=\"" + escapeHtml(name) + (entry->d_type == DT_DIR ? "/" : "") + "\">" 
                + escapeHtml(name) + "</a></li>";
    }

    html += "</ul></body></html>";
    closedir(dir);

    return html;
}

bool GetHandler::_isMethodAllowed(const std::string& method)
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

void GetHandler::_setContentType(const std::string& path)
{
    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos) {
        _contentType = "application/octet-stream";
        return;
    }

    std::string ext = path.substr(pos);
    if (ext == ".html" || ext == ".htm")
        _contentType = "text/html";
    else if (ext == ".css")
        _contentType = "text/css";
    else if (ext == ".js")
        _contentType = "application/javascript";
    else if (ext == ".json")
        _contentType = "application/json";
    else if (ext == ".xml")
        _contentType = "application/xml";
    else if (ext == ".png")
        _contentType = "image/png";
    else if (ext == ".jpg" || ext == ".jpeg")
        _contentType = "image/jpeg";
    else if (ext == ".gif")
        _contentType = "image/gif";
    else if (ext == ".svg")
        _contentType = "image/svg+xml";
    else if (ext == ".ico")
        _contentType = "image/x-icon";
    else if (ext == ".pdf")
        _contentType = "application/pdf";
    else if (ext == ".txt")
        _contentType = "text/plain";
    else if (ext == ".mp4")
        _contentType = "video/mp4";
    else if (ext == ".webm")
        _contentType = "video/webm";
    else if (ext == ".mp3")
        _contentType = "audio/mpeg";
    else if (ext == ".wav")
        _contentType = "audio/wav";
    else if (ext == ".zip")
        _contentType = "application/zip";
    else
        _contentType = "application/octet-stream";
}


void GetHandler::handle()
{
    std::string fullPath = _buildFullPath();
    struct stat fileInfo;

    if (stat(fullPath.c_str(), &fileInfo) != 0) {
        _statusCode = 404;
        return;
    }

    // Check CGI
    if (_location != NULL && !_location->getcgipass().empty()) {
        if (_isCgiFile(fullPath)) {
            CGI cgi;
            cgi.setScriptPath(fullPath);
            
            size_t pos = fullPath.find_last_of(".");
            std::string ext = (pos != std::string::npos) ? fullPath.substr(pos) : "";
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
        }
    }

    // Handle directories
    if (S_ISDIR(fileInfo.st_mode)) {
        // Redirect to trailing slash if missing
        std::string reqPath = _request.getPath();
        if (reqPath[reqPath.length() - 1] != '/') {
            _statusCode = 301;
            // Location header would be set by caller
            _body = "";
            return;
        }

        // Look for index files
        std::vector<std::string> indices;
        if (_location != NULL && !_location->getindex().empty())
            indices = _location->getindex();
        else
            indices = _server.getindex();

        bool indexFound = false;
        for (size_t i = 0; i < indices.size(); ++i) {
            std::string indexPath = fullPath;
            if (fullPath[fullPath.length() - 1] != '/')
                indexPath += "/";
            indexPath += indices[i];

            if (access(indexPath.c_str(), R_OK) == 0) {
                int status = 200;
                FileUtils::readFileBinary(indexPath, _body, status);
                _setContentType(indexPath);
                indexFound = true;
                break;
            }
        }

        if (!indexFound) {
            if (_location && _location->getautoindex()) {
                _body = _generateAutoindex(fullPath);
                _statusCode = 200;
                _contentType = "text/html";
            } else {
                _statusCode = 403;
            }
        }
    }
    else {
        int status = 200;
        FileUtils::readFileBinary(fullPath, _body, status);
        _statusCode = status;
        _setContentType(fullPath);
    }
}

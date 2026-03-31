#include "../cgi/CGI.hpp"
#include <sstream>
#include "HttpResponse.hpp"
#include <cstdio>

HttpResponse::HttpResponse(HttpRequest req, Server& srv) 
    : _request(req), _server(srv), _location(NULL), _statusCode(200)
{
    fill_statusmap();
    _matchLocation(); 
}

std::string HttpResponse::getResponseFilePath() const
{
    return responseFilePath;
}

void HttpResponse::_matchLocation() {
    std::string uri = _request.getUri();
    std::vector<Location>& locations = _server.getlocation();
    size_t maxLength = 0;

    for (size_t i = 0; i < locations.size(); ++i) {
        std::string locPath = locations[i].getpath();
        
        if (uri.compare(0, locPath.length(), locPath) == 0) 
        {
            if (uri.length() == locPath.length() || uri[locPath.length()] == '/' || locPath == "/") {
                if (locPath.length() >= maxLength) {
                    maxLength = locPath.length();
                    _location = &locations[i];
                }
            }
        }
    }
}

void HttpResponse::setreasonPhrase() 
{
    if (_statusMap.find(_statusCode) != _statusMap.end()) 
        _reasonPhrase = _statusMap[_statusCode];
    else
        _reasonPhrase = "Unknown Status";
}

void HttpResponse::sethttpversion(std::string httpversion) 
{
    _httpversion = httpversion;
}

void HttpResponse::setContentType(const std::string& path) 
{
    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos)
    {
        _contentType = "application/octet-stream";  
        return;
    }
    std::string ext = path.substr(pos + 1);

    std::map<std::string, std::string> Types;
    Types["html"] = "text/html";
    Types["htm"]  = "text/html";
    Types["css"]  = "text/css";
    Types["js"]   = "application/javascript";
    Types["jpg"]  = "image/jpeg";
    Types["jpeg"] = "image/jpeg";
    Types["png"]  = "image/png";
    Types["gif"]  = "image/gif";
    Types["svg"]  = "image/svg+xml";
    Types["ico"]  = "image/x-icon";
    Types["json"] = "application/json";
    Types["xml"]  = "application/xml";
    Types["pdf"]  = "application/pdf";
    Types["mp4"]  = "video/mp4";
    Types["txt"]  = "text/plain";

    if (Types.count(ext))
        _contentType = Types[ext];
    else 
        _contentType = "application/octet-stream"; 
}

std::string HttpResponse::_buildFullPath() 
{
    std::string root;
    std::string fullPath;

    if (_location != NULL && !_location->getroot().empty()) 
        root = _location->getroot();
    else 
        root = _server.getroot();
    fullPath = root + _request.getPath();
    return fullPath;
}

bool HttpResponse::_isMethodAllowed(const std::string& method) {

    if (!_location) 
        return true;

    std::vector<std::string>& allowed = _location->getallowmethods();
    if (allowed.empty()) 
        return true;
    for (size_t i = 0; i < allowed.size(); ++i) 
    {
        if (allowed[i] == method) 
            return true; 
    }
    return false;
}

std::string HttpResponse::_generateAutoindex(const std::string& directoryPath) 
{
    DIR* dir = opendir(directoryPath.c_str());
    if (!dir) 
        return "";
    
    std::string html = "<html><head><title>Index of " + _request.getUri() + "</title></head><body>";
    html += "<h1>Index of " + _request.getUri() + "</h1><hr><ul>";

    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) 
    {
        std::string name = entry->d_name;
        html += "<li><a href=\"" + name + (entry->d_type == DT_DIR ? "/" : "") + "\">" + name + "</a></li>";
    }
    closedir(dir);
    html += "</ul><hr></body></html>";
    return html;
}

void HttpResponse::setContentLength(size_t value)
{
    std::stringstream ss;
    ss << value;
    _contentLength = ss.str();
}

void HttpResponse::fill_statusmap()
{
    _statusMap[200] = "OK";
    _statusMap[201] = "Created";
    _statusMap[202] = "Accepted";
    _statusMap[204] = "No Content";
    _statusMap[301] = "Moved Permanently";
    _statusMap[302] = "Moved Temporarily";
    _statusMap[304] = "Not Modified";
    _statusMap[400] = "Bad Request";
    _statusMap[401] = "Unauthorized";
    _statusMap[403] = "Forbidden";
    _statusMap[404] = "Not Found";
    _statusMap[405] = "Method Not Allowed";
    _statusMap[413] = "Payload Too Large";
    _statusMap[500] = "Internal Server Error";
    _statusMap[501] = "Not Implemented";
    _statusMap[502] = "Bad Gateway";
    _statusMap[503] = "Service Unavailable";
}

void HttpResponse::readfile(std::string& path)
{
    if (access(path.c_str(), F_OK) == -1) 
    {
        _statusCode = 404;
        return;
    }
    if (access(path.c_str(), R_OK) == -1) 
    {
        _statusCode = 403;
        return;
    }

    // If it is an error page, we read the text to change the numbers inside it
    if (this->_statusCode >= 400) 
    {
        std::ifstream file(path.c_str(), std::ios::binary); 
        if(!file.is_open()) {
            this->_statusCode = 500;
            return;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        this->_body = buffer.str();

        std::string codePlaceholder = "{{STATUS_CODE}}";
        size_t posCode = _body.find(codePlaceholder);
        if (posCode != std::string::npos) {
            std::stringstream ss;
            ss << _statusCode;
            _body.replace(posCode, codePlaceholder.length(), ss.str());
        }

        std::string phrasePlaceholder = "{{REASON_PHRASE}}";
        size_t posPhrase = _body.find(phrasePlaceholder);
        if (posPhrase != std::string::npos) {
            _body.replace(posPhrase, phrasePlaceholder.length(), _statusMap[_statusCode]);
        }

        std::stringstream ss_len;
        ss_len << _body.length();
        this->_contentLength = ss_len.str();
        file.close(); 
    }
    else 
    {
        // For normal files (images, videos), we just save the path and leave the text empty
        struct stat fileStat;
        if (stat(path.c_str(), &fileStat) == 0) 
        {
            std::stringstream ss;
            ss << fileStat.st_size;
            this->_contentLength = ss.str();
            
            this->responseFilePath = path; 
            this->_body = ""; 
        }
        else 
        {
            this->_statusCode = 500;
        }
    }
}

void HttpResponse::_loadErrorPage() 
{
    setreasonPhrase();

    std::string errorPath = _server.getroot() + _server.geterrorpage(); 

    if (!errorPath.empty() && access(errorPath.c_str(), R_OK) == 0) 
    {
        readfile(errorPath); 
        if (_statusCode != 500 && _statusCode != 403)
            return;
    }
    
    std::stringstream ss;
    std::string statusCode;
    std::stringstream codeStream;
    codeStream << _statusCode;
    statusCode = codeStream.str();
    
    std::string reasonPhrase = "Unknown Error";
    if (_statusMap.find(_statusCode) != _statusMap.end()) {
        reasonPhrase = _statusMap[_statusCode];
    }
    
    ss << "<!DOCTYPE html>\n"
       << "<html lang=\"en\">\n"
       << "<head>\n"
       << "    <meta charset=\"UTF-8\">\n"
       << "    <title>" << statusCode << " " << reasonPhrase << "</title>\n"
       << "    <style>\n"
       << "        body { font-family: sans-serif; background: linear-gradient(135deg, #667eea 0%, #764ba2 100%); min-height: 100vh; display: flex; align-items: center; justify-content: center; }\n"
       << "        .container { background: white; border-radius: 10px; padding: 60px 40px; text-align: center; }\n"
       << "        .status-code { font-size: 120px; font-weight: 700; color: #667eea; }\n"
       << "        .status-text { font-size: 32px; color: #333; }\n"
       << "    </style>\n"
       << "</head>\n"
       << "<body>\n"
       << "    <div class=\"container\">\n"
       << "        <div class=\"status-code\">" << statusCode << "</div>\n"
       << "        <div class=\"status-text\">" << reasonPhrase << "</div>\n"
       << "        <p>An error occurred while processing your request.</p>\n"
       << "    </div>\n"
       << "</body>\n"
       << "</html>";
    
    _body = ss.str();
    _contentType = "text/html";
    setContentLength(_body.length());
}

bool HttpResponse::_isCgiFile(const std::string& path) 
{
    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos) return false;
    
    std::string ext = path.substr(pos);
    return (ext == ".py" || ext == ".sh" || ext == ".php" || ext == ".cgi");
}

void HttpResponse::handleGet() 
{
    std::string fullPath = _buildFullPath();
    struct stat fileInfo;

    if (stat(fullPath.c_str(), &fileInfo) != 0) {
        _statusCode = 404; 
        return;
    }

    if (_location != NULL && !_location->getcgipass().empty()) 
    {
        if (_isCgiFile(fullPath)) 
        {
            CGI cgi;
            cgi.setScriptPath(fullPath);
            std::string ext = fullPath.substr(fullPath.find_last_of("."));
            cgi.setInterpreter(_location->getcgipass()[ext]);
            cgi.buildEnvironment(_request, _server, *_location);
            
            if (cgi.startCGI()) {
                while (!cgi.isDone()) {
                    cgi.readOutputChunk();
                }
                cgi.parseOutput();
                _body = cgi.getOutput();
                _statusCode = 200;
                _contentType = "text/html"; // Default fallback
            } else {
                _statusCode = 500;
            }
            return;
        }
    }
    
    // Check if it's a directory and if path needs trailing slash
    if (S_ISDIR(fileInfo.st_mode)) 
    {
        std::string path = _request.getPath();
        if (!path.empty() && path[path.length() - 1] != '/') 
        {
            // Directory without trailing slash → redirect
            _statusCode = 301;
            std::string redirectPath = path + "/";
            std::string queryString = _request.getQueryString();
            if (!queryString.empty()) {
                redirectPath += "?" + queryString;
            }
            _headers["Location"] = redirectPath;
            return;
        }
    
        std::vector<std::string> indices;
        
        if (_location != NULL) 
            indices = _location->getindex();
        else 
            indices = _server.getindex();

        bool indexFound = false;

        for (size_t i = 0; i < indices.size(); ++i) 
        {
            std::string indexPath = fullPath;
            if (fullPath[fullPath.length() - 1] != '/') 
                indexPath += "/";
            indexPath += indices[i];

            if (access(indexPath.c_str(), R_OK) == 0) 
            {
                readfile(indexPath);      
                setContentType(indexPath); 
                indexFound = true;
                break;                    
            }
        }
        
        if (!indexFound) 
        {
            if (_location && _location->getautoindex()) 
            {
                _body = _generateAutoindex(fullPath);
                _statusCode = 200;
                _contentType = "text/html";
                setContentLength(_body.length());
            } else 
            {
                _statusCode = 403;
            }
        }
    } else 
    {
        readfile(fullPath);
        setContentType(fullPath);
    }
}

void HttpResponse::handlePost() 
{
    if (_location != NULL && !_location->getcgipass().empty()) {
        std::string fullPath = _buildFullPath();
        if (_isCgiFile(fullPath)) {
            CGI cgi;
            cgi.setScriptPath(fullPath);
            std::string ext = fullPath.substr(fullPath.find_last_of("."));
            cgi.setInterpreter(_location->getcgipass()[ext]);
            cgi.buildEnvironment(_request, _server, *_location);
            cgi.setRequestBody(_request.getBody());
            if (cgi.startCGI()) {
                while (!cgi.isDone()) {
                    cgi.writeBodyChunk();
                    cgi.readOutputChunk();
                }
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
    if (_request.getBody().length() > _server.getmaxBody()) 
    {
        _statusCode = 413; 
        return;
    }

    std::string uploadDir;
    if (_location != NULL && !_location->getuploadstore().empty()) 
        uploadDir = _location->getuploadstore();
    else 
        uploadDir = "./www/uploads";

    std::string fileName = _request.getPath().substr(_request.getPath().find_last_of("/") + 1);
    if (fileName.empty() || fileName == " ") fileName = "uploaded_file.bin";
    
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
                            std::string extractedName = partHeaders.substr(fnPos + 10, fnEnd - fnPos - 10);
                            if (!extractedName.empty()) {
                                fileName = extractedName;
                            }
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

    std::ofstream file(fullPath.c_str(), std::ios::out | std::ios::binary);
    if (!file.is_open()) 
    { 
        _statusCode = 500; 
        return; 
    }

    file.write(fileData.c_str(), fileData.length());
    file.close();
    
    _statusCode = 201; 
    _body = "<html><body><h1>File Created Successfully!</h1></body></html>";
    _contentType = "text/html";
    setContentLength(_body.length());
}

void HttpResponse::handleDelete() 
{
    std::string fullPath = _buildFullPath();
    struct stat fileInfo;

    if (stat(fullPath.c_str(), &fileInfo) != 0) 
    { 
        _statusCode = 404; 
        return; 
    }

    if (S_ISDIR(fileInfo.st_mode)) 
    { 
        _statusCode = 403; 
        return; 
    } 

    if (std::remove(fullPath.c_str()) == 0) 
    {
        _statusCode = 204;
        _body = "";
        setContentLength(0);
    }
    else 
        _statusCode = 500;
}

static std::string intToString(long long num)
{
    std::stringstream ss;
    ss << num;
    return ss.str();
}
std::string HttpResponse::generateFinalResponse()
{
    // 1. Ensure the reason phrase (e.g., "OK", "Not Found") is always set
    setreasonPhrase();

    // Force HTTP/1.0 for all responses
    _httpversion = "HTTP/1.0"; 
    
    std::string response = _httpversion + " " + intToString(_statusCode) + " " + _reasonPhrase + "\r\n";
    
    // Add standard headers
    if (!_contentType.empty())
        response += "Content-Type: " + _contentType + "\r\n";
    if (!_contentLength.empty())
        response += "Content-Length: " + _contentLength + "\r\n";
    
    // 2. Loop through and add any custom headers (like 'Location' for redirects)
    for (std::map<std::string, std::string>::iterator it = _headers.begin(); it != _headers.end(); ++it) {
        response += it->first + ": " + it->second + "\r\n";
    }

    // HTTP/1.0 requires connections to be closed after the response
    response += "Connection: close\r\n";
    
    response += "\r\n"; // End of headers
    
    // 3. Append the in-memory body (for autoindex, error pages, etc.)
    if (!_body.empty()) {
        response += _body;
    }
    // 4. If responseFilePath is set, read and append the file content
    else if (!responseFilePath.empty()) {
        std::ifstream file(responseFilePath.c_str(), std::ios::in | std::ios::binary);
        if (file.is_open()) {
            std::stringstream buffer;
            buffer << file.rdbuf();
            response += buffer.str();
            file.close();
        }
    }
    
    return response;
}

std::string HttpResponse::buildResponse() 
{
    if (_request.hasError()) {
        _statusCode = _request.getStatusCode();
        _loadErrorPage();
        return generateFinalResponse();
    }

    if (_location != NULL && _location->getredirection().first != 0) 
    {
        _statusCode = _location->getredirection().first; 
        _headers["Location"] = _location->getredirection().second;
        return generateFinalResponse();
    }

    if (!_isMethodAllowed(_request.getMethod())) {
        _statusCode = 405; 
    } 
    else {
        if (_request.getMethod() == "GET") 
            handleGet();
        else if (_request.getMethod() == "POST") 
            handlePost();
        else if (_request.getMethod() == "DELETE") 
            handleDelete();
        else
            _statusCode = 501; 
    }

    if (_statusCode >= 400) 
        _loadErrorPage();

    return generateFinalResponse();
}

void HttpResponse::setHeader(const std::string& key, const std::string& value){
    _headers[key] = value;
}

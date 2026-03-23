#include "HttpResponse.hpp"

HttpResponse::HttpResponse(HttpRequest req, Server& srv) 
    : _request(req), _server(srv), _location(NULL), _statusCode(200) 
    {
    
    fill_statusmap();
    _matchLocation(); 
}

void HttpResponse::_matchLocation() {
    std::string uri = _request.getPath();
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

std::string getCurrentDate() {
    char buffer[100];
    time_t now = time(0);
    struct tm *gmt = gmtime(&now);
    
    strftime(buffer, sizeof(buffer), "%a, %d %b %Y %H:%M:%S GMT", gmt);
    return std::string(buffer);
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
            return true; // Match found: the method is authorized
    }
    return false;
}

static std::string escapeHtml(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        switch (s[i]) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            default:   out += s[i];
        }
    }
    return out;
}

std::string HttpResponse::_generateAutoindex(const std::string& directoryPath) 
{
    DIR* dir = opendir(directoryPath.c_str());
    if (!dir) 
        return "";
    std::string safeUri = escapeHtml(_request.getUri());
    std::string html = "<html><head><title>Index of " + safeUri + "</title></head><body>";
    html += "<h1>Index of " + safeUri + "</h1><hr><ul>";

    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) 
    {
        std::string name = escapeHtml(entry->d_name);
        html += "<li><a href=\"" + name + (entry->d_type == DT_DIR ? "/" : "") + "\">" + name + "</a></li>";
    }
    closedir(dir);
    //Close the list and HTML tags before returning the complete body string
    html += "</ul><hr></body></html>";
    return html;
}

void HttpResponse::readfile(std::string& path)
{
    /** 1. Check if the file is accessible for reading */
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
    /** 2. Open the file in binary mode to handle all content types */
    std::ifstream file(path.c_str(), std::ios::binary); 
    if(!file.is_open())
    {
        this->_statusCode = 500;
        return;
    }

    /** 3. Read the entire file content into the response body buffer */
    std::stringstream buffer;
    buffer << file.rdbuf();
    this->_body = buffer.str();

    /** 4. DYNAMIC REPLACEMENT: If we are serving an error page (status >= 400) */
    if (this->_statusCode >= 400) 
    {
        // Replace Status Code (e.g., 404)
        std::string codePlaceholder = "{{STATUS_CODE}}";
        size_t posCode = _body.find(codePlaceholder);
        if (posCode != std::string::npos) 
        {
            std::stringstream ss;
            ss << _statusCode;
            _body.replace(posCode, codePlaceholder.length(), ss.str());
        }

        // Replace Reason Phrase (e.g., Not Found)
        std::string phrasePlaceholder = "{{REASON_PHRASE}}";
        size_t posPhrase = _body.find(phrasePlaceholder);
        if (posPhrase != std::string::npos) 
        {
            _body.replace(posPhrase, phrasePlaceholder.length(), _statusMap[_statusCode]);
        }
    }

    /** 5. Update Content-Length after potential replacements */
    std::stringstream ss_len;
    ss_len << _body.length();
    this->_contentLength = ss_len.str();
    
    file.close(); 
}


void HttpResponse::_loadErrorPage() 
{
    setreasonPhrase();

    int savedStatus = _statusCode;
    std::string errorPath = _server.getroot() + _server.geterrorpage(); 

    if (!_server.geterrorpage().empty() && access(errorPath.c_str(), R_OK) == 0) 
    {
        readfile(errorPath); 
        
        if (_statusCode == savedStatus)
        {
            _contentType = "text/html";
            return;
        }
        _statusCode = savedStatus;
    }
    //NO Custom Error Page or Failed to Load: Generate a Simple Default Error Page
    _body = "<html><body style='text-align:center;'>";
    _body += "<h1>Error " + _statusMap[_statusCode] + "</h1>";
    _body += "<p>The server encountered an issue while processing your request.</p>";
    _body += "<hr><small>MyWebserv/1.0</small></body></html>";
    
    _contentType = "text/html";
    setContentLength(_body.length());
}

bool HttpResponse::_isCgiFile(const std::string& path) 
{
    size_t pos = path.find_last_of(".");
    if (pos == std::string::npos) return false;
    
    std::string ext = path.substr(pos);
    /** Check if extension matches common CGI extensions */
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
        /** If the file has a CGI extension (e.g., .py), handle it as CGI */
        if (_isCgiFile(fullPath)) 
        {
            // _handleCgi(); 
            return;
        }
    }
    if (S_ISDIR(fileInfo.st_mode)) 
    {
        // Redirect /dir to /dir/ if missing trailing slash
        std::string reqPath = _request.getPath();
        if (reqPath[reqPath.length() - 1] != '/') {
            _statusCode = 301;
            std::string redirectTarget = reqPath + "/";
            if (!_request.getQueryString().empty())
                redirectTarget += "?" + _request.getQueryString();
            _headers["Location"] = redirectTarget;
            _body = "";
            setContentLength(0);
            return;
        }

        std::vector<std::string> indices;

        if (_location != NULL && !_location->getindex().empty()) 
        {
            /** Use the index list defined in the specific Location block */
            indices = _location->getindex();
        } 
        else 
        {
            /** Fallback to the global Server index list if no Location matches */
            indices = _server.getindex();
        }

        bool indexFound = false;

        /** 3. Iterate through the potential index files */
        for (size_t i = 0; i < indices.size(); ++i) 
        {
            
            /** Construct the path: Ensure there's a '/' between directory and filename */
            std::string indexPath = fullPath;
            if (fullPath[fullPath.length() - 1] != '/') 
            {
                indexPath += "/";
            }
            indexPath += indices[i];

            /** 4. Check if the index file exists and is readable */
            if (access(indexPath.c_str(), R_OK) == 0) 
            {
                readfile(indexPath);      /** Load content into _body */
                setContentType(indexPath); /** Determine MIME type (e.g., text/html) */
                indexFound = true;
                break;                    /** Stop searching once a valid index is found */
            }
    }
    // 5. If no index file is found, check if autoindex is enabled for this location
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
    // 1. Check if CGI is configured for this location and if the requested URI matches a CGI file
    if (_location != NULL && !_location->getcgipass().empty()) {
        if (_isCgiFile(_request.getPath())) {
            // _handleCgi(); 
            return;
        }
    }
    if (_request.getBody().length() > _server.getmaxBody()) 
    {
        _statusCode = 413; // Payload Too Large
        return;
    }

    std::string uploadDir;
    if (_location != NULL && !_location->getuploadstore().empty()) 
        uploadDir = _location->getuploadstore();
    else 
    {
        uploadDir = _server.getroot();
        if (!uploadDir.empty() && uploadDir[uploadDir.length() - 1] != '/')
            uploadDir += "/";
        uploadDir += "uploads";
    }

    /** 3. Extract Filename from URI and construct the full destination path */
    std::string fileName = _request.getPath().substr(_request.getPath().find_last_of("/") + 1);
    std::string fullPath = uploadDir + "/" + fileName;

    /** 4. File Operation: Open file in binary mode for writing */
    std::ofstream file(fullPath.c_str(), std::ios::out | std::ios::binary);
    if (!file.is_open()) 
    { 
        _statusCode = 500; // Internal Server Error (e.g., directory missing or permissions)
        return; 
    }

    /** 5. Write the binary data from the request body to the file */
    file.write(_request.getBody().c_str(), _request.getBody().length());
    file.close();
    
    /** 6. Set Success Status: 201 Created and provide a confirmation body */
    _statusCode = 201; 
    _body = "<html><body><h1>File Created Successfully!</h1></body></html>";
    _contentType = "text/html";
    setContentLength(_body.length());
}


void HttpResponse::handleDelete() 
{
    std::string fullPath = _buildFullPath();
    struct stat fileInfo;

    /** 2. Check if the file exists using 'stat' )  */
    if (stat(fullPath.c_str(), &fileInfo) != 0) 
    { 
        _statusCode = 404; // Not Found
        return; 
    }

    /** 3. Security: Prevent directory deletion to avoid crashing the server */
    if (S_ISDIR(fileInfo.st_mode)) 
    { 
        _statusCode = 403; // Forbidden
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

std::string HttpResponse::generateFinalResponse()
{
    setreasonPhrase();
    sethttpversion(_request.getHttpVersion().empty() ? "HTTP/1.1" : _request.getHttpVersion());

    std::stringstream res;
    res << _httpversion << " " << _statusCode << " " << _reasonPhrase << "\r\n";

    _headers["Date"] = getCurrentDate(); 
    _headers["Server"] = "MyWebserv/1.0";
    _headers["Content-Type"] = _contentType.empty() ? "text/html" : _contentType;
    _headers["Content-Length"] = _contentLength;

    for (std::map<std::string, std::string>::iterator it = _headers.begin(); it != _headers.end(); ++it) {
        res << it->first << ": " << it->second << "\r\n";
    }
    
    res << "\r\n" << _body;  
    return res.str();
}

std::string HttpResponse::buildResponse() 
{
    // 0. If the request itself had a parse error, return error immediately
    if (_request.hasError()) {
        _statusCode = _request.getStatusCode();
        _loadErrorPage();
        return generateFinalResponse();
    }

    // check for redirection
    if (_location != NULL && _location->getredirection().first != 0) 
    {
        _statusCode = _location->getredirection().first; 
        _headers["Location"] = _location->getredirection().second;
        _body = "";
        setContentLength(0);
        return generateFinalResponse();
    }

    /** 2. Check if the HTTP Method is allowed for this specific route */
    if (!_isMethodAllowed(_request.getMethod())) {
        _statusCode = 405; // Method Not Allowed
    } 
    else {
        /** 3. Route to the appropriate handler based on the Method */
        if (_request.getMethod() == "GET") 
            handleGet();
        else if (_request.getMethod() == "POST") 
            handlePost();
        else if (_request.getMethod() == "DELETE") 
            handleDelete();
        else
            _statusCode = 501; // Not Implemented for other methods
    }

    /** 4. Error Handling: If any stage set a status >= 400, load the error page */
    if (_statusCode >= 400) 
        _loadErrorPage();

    /** 5. Final Step: Convert the response object into a raw HTTP string */
    return generateFinalResponse();
}
#include "HttpResponse.hpp"

HttpResponse::HttpResponse() :  _statusCode(200), _body("") , _contentLength(0) {};
HttpResponse::HttpResponse(HttpRequest req) : _request(req) {};

void HttpResponse::setHeader(const std::string& key, const std::string& value) 
{
    _headers[key] = value;
}
void HttpResponse::setStatuCode(int code)
{
    _statusCode = code ;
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
    _statusMap[500] = "Internal Server Error";
    _statusMap[501] = "Not Implemented";
    _statusMap[502] = "Bad Gateway";
    _statusMap[503] = "Service Unavailable";
}

void HttpResponse::sethttpversion(std::string httpversion)
{
    _httpversion= httpversion ;
}
void HttpResponse::setreasonPhrase()
{
    fill_statusmap();
    _reasonPhrase = _statusMap[_statusCode];
}

std::string getCurrentDate() {
    char buffer[100];
    time_t now = time(0);
    struct tm *gmt = gmtime(&now);
    
    strftime(buffer, sizeof(buffer), "%a, %d %b %Y %H:%M:%S GMT", gmt);
    return std::string(buffer);
}

void HttpResponse::setContentType(std::string path) 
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
    Types["css"]  = "text/css";
    Types["js"]   = "application/javascript";
    Types["jpg"]  = "image/jpeg";
    Types["jpeg"] = "image/jpeg";
    Types["png"]  = "image/png";
    Types["txt"]  = "text/plain";

    if (Types.count(ext))
        _contentType = Types[ext];
    else 
        _contentType = "application/octet-stream"; 
}

void HttpResponse::setContentLength(int value)
{
    std::stringstream ss;
    ss << value;
    _contentLength = ss.str();
}

bool HttpResponse::isCgiRequest(const std::string& path)
{
    size_t lastSlash = path.find_last_of("/");
    std::string fileName = (lastSlash == std::string::npos) ? path : path.substr(lastSlash + 1);

    size_t pos = fileName.find_last_of(".");
    if (pos == std::string::npos)
        return false;

    std::string ext = fileName.substr(pos);
    
    if (ext == ".py" || ext == ".php" || ext == ".sh" || ext == ".cgi") //file MIME type cgi
        return true;

    return false;
}

void HttpResponse::readfile(std::string& path)
{
    
    if (access(path.c_str(), R_OK) == -1) 
    {
        this->_statusCode = 403;
        return;
    }

    std::ifstream file(path.c_str(), std::ios::binary); 
    if(!file.is_open())
    {
        this->_statusCode = 500;
        return;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    this->_body = buffer.str();

    std::stringstream ss;
    ss << _body.length();
    this->_contentLength = ss.str();
    
    file.close(); 
}

int HttpResponse::map_uri(std::string &path, struct stat *buf)
{
    int state = stat(path.c_str(), buf);
    if (state == -1) {
        this->_statusCode = 404; 
        return -1; 
    }

    if (S_ISREG(buf->st_mode)) 
    {
        this->_statusCode = 200;
        std::stringstream ss;
        ss << buf->st_size;
        this->_contentLength = ss.str();
        return 1; 
    }
    else if (S_ISDIR(buf->st_mode))
    {
        if (path[path.length() - 1] != '/')
        {
            this->_statusCode = 301;
            std::string uri = _request.getUri();
            size_t qPos = uri.find('?');
            if (qPos != std::string::npos)
                uri.insert(qPos, "/");
            else
                uri += "/";
            _headers["Location"] = uri;
            return 2;
        }
        path += "index.html"; 
        return map_uri(path, buf); 
    }
    return 0;
}
void HttpResponse::handleGet()
{
    std::string fullPath = "./www" + _request.getUri();
    struct stat fileInfo;
    
    int i = map_uri(fullPath, &fileInfo);
    
    if (i == 1) 
    {
        if (isCgiRequest(fullPath))
            executeCgi(fullPath); 
        else 
        {
            readfile(fullPath);
            if (_statusCode == 200)
                setContentType(fullPath);
            else 
            {
                setreasonPhrase();
                _body = "<html><body><h1>" + _reasonPhrase + "</h1></body></html>";
                std::stringstream ss;
                ss << _body.length();
                _contentLength = ss.str();
                _contentType = "text/html";
            }
        }
    }
    else if (i == 2) 
        _statusCode = 301;
    else 
    { 
        _statusCode = 404;
        setreasonPhrase();
        _body = "<html><body><h1>" + _reasonPhrase + "</h1></body></html>";
        std::stringstream ss;
        ss << _body.length();
        _contentLength = ss.str();
        _contentType = "text/html";
    }
}
void HttpResponse::handleDelete()
{
    std::string fullPath = "./www" + _request.getUri();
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

    if (unlink(fullPath.c_str()) == 0) 
    {
        _statusCode = 204;
        _body = ""; 
        _contentLength = "0";
    } 
    else 
    {
        _statusCode = 500; 
    }
}

void HttpResponse::executeCgi(const std::string& path)
{
    if (path.empty())
        return;
    
}

void HttpResponse::handlePost()
{
    std::string fullPath = "./www/uploads" + _request.getUri();

    if (isCgiRequest(fullPath))
    {
        executeCgi(fullPath);
        return;
    }
    
    // Check if the directory exists
    struct stat st;
    if (stat("./www/uploads", &st) == -1) {
        mkdir("./www/uploads", 0777); 
    }

    const std::string& body = _request.getBody(); 
    std::ofstream file(fullPath.c_str(), std::ios::out | std::ios::binary);
    if (!file.is_open())
    {
        this->_statusCode = 500; 
        return;
    }
    file.write(body.c_str(), body.length());
    file.close();
    if (file.fail()) 
    {
        this->_statusCode = 500;
        return;
    }
    _statusCode = 201; 
    _body = "<html><body><h1>File Created Successfully!</h1></body></html>";
    _contentLength = "65";
    _contentType = "text/html";
    _headers["Location"] = _request.getUri();
}
std::string HttpResponse::generateFinalResponse()
{
    setreasonPhrase(); //
    sethttpversion(_request.getHttpVersion());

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
    this->_body = "";
    this->_contentLength = "0";
    this->_statusCode = 200;

    std::string method = _request.getMethod();

    if (method == "GET") 
        handleGet();
    else if (method == "POST") 
        handlePost(); 
    else if (method == "DELETE") 
        handleDelete();
    else 
        _statusCode = 405; 

    return generateFinalResponse();
}
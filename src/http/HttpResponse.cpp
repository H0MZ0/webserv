#include "HttpResponse.hpp"
#include "GetHandler.hpp"
#include "PostHandler.hpp"
#include "DeleteHandler.hpp"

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

void HttpResponse::readfile(std::string& path)
{
    // Use binary-safe file reading
    FileUtils::readFileBinary(path, _body, _statusCode);
    
    // Update content length
    std::stringstream ss;
    ss << _body.length();
    _contentLength = ss.str();
    
    // Handle error page placeholders
    if (_statusCode >= 400) 
    {
        std::string codePlaceholder = "{{STATUS_CODE}}";
        size_t posCode = _body.find(codePlaceholder);
        if (posCode != std::string::npos) 
        {
            std::stringstream ss_code;
            ss_code << _statusCode;
            _body.replace(posCode, codePlaceholder.length(), ss_code.str());
        }

        std::string phrasePlaceholder = "{{REASON_PHRASE}}";
        size_t posPhrase = _body.find(phrasePlaceholder);
        if (posPhrase != std::string::npos) 
        {
            _body.replace(posPhrase, phrasePlaceholder.length(), _statusMap[_statusCode]);
        }
    }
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
    
    // Generate modern professional error page
    std::stringstream ss;
    std::string statusCode;
    std::stringstream codeStream;
    codeStream << _statusCode;
    statusCode = codeStream.str();
    
    std::string reasonPhrase = "Unknown Error";
    if (_statusMap.find(_statusCode) != _statusMap.end()) {
        reasonPhrase = _statusMap[_statusCode];
    }
    
    // Determine user-friendly message based on status code
    std::string userMessage;
    if (_statusCode == 400) {
        userMessage = "The request you made is invalid or malformed. Please check your input and try again.";
    } else if (_statusCode == 401) {
        userMessage = "You need to authenticate to access this resource.";
    } else if (_statusCode == 403) {
        userMessage = "You don't have permission to access this resource.";
    } else if (_statusCode == 404) {
        userMessage = "The page or resource you requested could not be found.";
    } else if (_statusCode == 405) {
        userMessage = "The HTTP method used is not allowed for this resource.";
    } else if (_statusCode == 413) {
        userMessage = "The request payload is too large. Please reduce the size and try again.";
    } else if (_statusCode == 500) {
        userMessage = "An internal server error occurred. Please try again later.";
    } else if (_statusCode == 501) {
        userMessage = "This functionality is not implemented on the server.";
    } else if (_statusCode == 502) {
        userMessage = "The server received an invalid response from an upstream server.";
    } else if (_statusCode == 503) {
        userMessage = "The server is temporarily unavailable. Please try again later.";
    } else {
        userMessage = "An error occurred while processing your request.";
    }
    
    ss << "<!DOCTYPE html>\n"
       << "<html lang=\"en\">\n"
       << "<head>\n"
       << "    <meta charset=\"UTF-8\">\n"
       << "    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
       << "    <title>" << statusCode << " " << reasonPhrase << "</title>\n"
       << "    <style>\n"
       << "        * {\n"
       << "            margin: 0;\n"
       << "            padding: 0;\n"
       << "            box-sizing: border-box;\n"
       << "        }\n"
       << "        body {\n"
       << "            font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', 'Roboto', 'Oxygen', 'Ubuntu', 'Cantarell', sans-serif;\n"
       << "            background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);\n"
       << "            min-height: 100vh;\n"
       << "            display: flex;\n"
       << "            align-items: center;\n"
       << "            justify-content: center;\n"
       << "            padding: 20px;\n"
       << "        }\n"
       << "        .container {\n"
       << "            background: white;\n"
       << "            border-radius: 10px;\n"
       << "            box-shadow: 0 10px 40px rgba(0, 0, 0, 0.15);\n"
       << "            padding: 60px 40px;\n"
       << "            max-width: 600px;\n"
       << "            text-align: center;\n"
       << "        }\n"
       << "        .status-code {\n"
       << "            font-size: 120px;\n"
       << "            font-weight: 700;\n"
       << "            color: #667eea;\n"
       << "            margin-bottom: 20px;\n"
       << "            line-height: 1;\n"
       << "        }\n"
       << "        .status-text {\n"
       << "            font-size: 32px;\n"
       << "            font-weight: 600;\n"
       << "            color: #333;\n"
       << "            margin-bottom: 20px;\n"
       << "        }\n"
       << "        .message {\n"
       << "            font-size: 16px;\n"
       << "            color: #666;\n"
       << "            line-height: 1.6;\n"
       << "            margin-bottom: 40px;\n"
       << "        }\n"
       << "        .action-button {\n"
       << "            display: inline-block;\n"
       << "            background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);\n"
       << "            color: white;\n"
       << "            padding: 12px 40px;\n"
       << "            text-decoration: none;\n"
       << "            border-radius: 5px;\n"
       << "            font-weight: 600;\n"
       << "            font-size: 16px;\n"
       << "            transition: transform 0.2s, box-shadow 0.2s;\n"
       << "        }\n"
       << "        .action-button:hover {\n"
       << "            transform: translateY(-2px);\n"
       << "            box-shadow: 0 5px 20px rgba(102, 126, 234, 0.4);\n"
       << "        }\n"
       << "        .footer {\n"
       << "            margin-top: 40px;\n"
       << "            font-size: 12px;\n"
       << "            color: #999;\n"
       << "            border-top: 1px solid #eee;\n"
       << "            padding-top: 20px;\n"
       << "        }\n"
       << "    </style>\n"
       << "</head>\n"
       << "<body>\n"
       << "    <div class=\"container\">\n"
       << "        <div class=\"status-code\">" << statusCode << "</div>\n"
       << "        <div class=\"status-text\">" << reasonPhrase << "</div>\n"
       << "        <p class=\"message\">" << userMessage << "</p>\n"
       << "        <a href=\"/\" class=\"action-button\">Back to Home</a>\n"
       << "        <div class=\"footer\">\n"
       << "            <p>Webserv v1.0</p>\n"
       << "        </div>\n"
       << "    </div>\n"
       << "</body>\n"
       << "</html>";
    
    _body = ss.str();
    _contentType = "text/html";
    setContentLength(_body.length());
}


void HttpResponse::handleGet() 
{
    GetHandler handler(_request, _server, _location, _statusCode, _body, _contentType);
    handler.handle();
    
    // Handle redirect location header if status is 301
    if (_statusCode == 301) {
        std::string redirectTarget = _request.getPath() + "/";
        if (!_request.getQueryString().empty())
            redirectTarget += "?" + _request.getQueryString();
        _headers["Location"] = redirectTarget;
    }
}

void HttpResponse::handlePost() 
{
    // Delegate to PostHandler
    PostHandler handler(_request, _server, _location, _statusCode, _body, _contentType);
    handler.handle();
}


void HttpResponse::handleDelete() 
{
    // Delegate to DeleteHandler
    DeleteHandler handler(_request, _server, _location, _statusCode, _body);
    handler.handle();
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
    if (_request.hasError()) {
        _statusCode = _request.getStatusCode();
        _loadErrorPage();
        return generateFinalResponse();
    }

    if (_location != NULL && _location->getredirection().first != 0) 
    {
        _statusCode = _location->getredirection().first; 
        _headers["Location"] = _location->getredirection().second;
        _body = "";
        setContentLength(0);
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
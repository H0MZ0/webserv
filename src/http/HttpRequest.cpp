#include "HttpRequest.hpp"

std::string toLower(std::string s) 
{
    for (size_t i = 0; i < s.length(); i++)
        s[i] = std::tolower(s[i]);
    return s;
}

std::string trim(const std::string& s) 
{
    std::string::size_type start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) 
        return "";
    std::string::size_type end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string HttpRequest::_decodePercent(std::string uri)
{
    std::string result;
    for (size_t i = 0; i < uri.length(); i++) 
    {
        if (uri[i] == '%' && i + 2 < uri.length()) 
        {
            std::string hex = uri.substr(i + 1, 2);
            char decodedChar = static_cast<char>(std::strtol(hex.c_str(), NULL, 16));
            result += decodedChar;
            i += 2;
        } 
        else 
        {
            result += uri[i];
        }
    }
    return result;
}


void HttpRequest::_handleHeader(const std::string& line) 
{
    size_t pos = line.find(":");
    if (pos == std::string::npos) 
    {
        _state = ERROR; _statusCode = 400;
        return;
    }
    std::string key = toLower(trim(line.substr(0, pos)));
    std::string value = trim(line.substr(pos + 1));
    _headers[key] = value;
}


void HttpRequest::_handleRequestLine(const std::string& line) 
{
    std::stringstream ss(line);
    std::string m, u, v, extra;

    if (!(ss >> m >> u >> v) || (ss >> extra)) 
    {
        _statusCode = 400; 
        _state = ERROR; 
        return;
    }

    if (m != "GET" && m != "POST" && m != "DELETE") 
    {
        _statusCode = 400; 
        _state = ERROR; 
        return;
    }

    u = _decodePercent(u);

    if (u.find("/../") != std::string::npos || (u.length() >= 3 && u.compare(u.length() - 3, 3, "/..") == 0)) 
    {
        _statusCode = 400; 
        _state = ERROR;
        return;
    }
    
    if (u.compare(0, 7, "http://") == 0) 
    {
        size_t pos = u.find('/', 7);
        u = (pos != std::string::npos) ? u.substr(pos) : "/";
    }

    if (u.empty() || u[0] != '/') 
    {
        _statusCode = 400; 
        _state = ERROR; 
        return;
    }
    
    if (v != "HTTP/1.0" && v != "HTTP/1.1") 
    {
        _statusCode = 400; 
        _state = ERROR; 
        return;
    }
    
    _method = m; 
    _uri = u; 
    _httpversion = v;
    _state = HEADERS;
}

void HttpRequest::_parse() 
{
    while (_state != DONE && _state != ERROR) 
    {
        if (_state == REQUEST_LINE || _state == HEADERS) 
        {
            size_t pos = _internalbuffer.find("\r\n");
            if (pos == std::string::npos) 
            {
                if (_internalbuffer.size() > MAX_HEADER_SIZE) 
                {
                    _state = ERROR; 
                    _statusCode = 400;
                }
                break;
            }
            std::string line = _internalbuffer.substr(0, pos);
            _internalbuffer.erase(0, pos + 2);

            if (_state == REQUEST_LINE) 
            {
                _handleRequestLine(line);
            } 
            else if (_state == HEADERS) 
            {
                if (line.empty()) 
                {
                    if (_httpversion == "HTTP/1.1" && _headers.find("host") == _headers.end()) 
                    {
                        _state = ERROR; 
                        _statusCode = 400;
                    } 
                    else if (_headers.count("transfer-encoding") && _headers["transfer-encoding"].find("chunked") != std::string::npos)
                    {
                        _state = CHUNK_SIZE;
                    }
                    else if (_headers.count("content-length")) 
                    {
                        _contentLength = std::strtoul(_headers["content-length"].c_str(), NULL, 10);
                        _state = (_contentLength > MAX_BODY_SIZE) ? ERROR : BODY;
                        if (_state == ERROR) 
                        _statusCode = 400; // Payload Too Large
                    } 
                    else if (_method == "POST") 
                    {
                        _state = ERROR; 
                        _statusCode = 400;
                    } 
                    else 
                    {
                        _state = DONE;
                    }
                } 
                else 
                {
                    _handleHeader(line);
                }
            }
        }
        else if (_state == CHUNK_SIZE)
        {
            size_t pos = _internalbuffer.find("\r\n");
            if (pos == std::string::npos)
                break;
            std::string line = _internalbuffer.substr(0, pos);
            _internalbuffer.erase(0, pos + 2);
            
            char *endptr;
            _currentChunkSize = std::strtoul(line.c_str(), &endptr, 16);
            if (*endptr != '\0' && *endptr != '\r' && *endptr != ' ' && *endptr != ';') {
                _state = ERROR;
                _statusCode = 400;
            } else if (_currentChunkSize == 0) {
                _state = DONE; // Actually need to consume the final \r\n, but simplified for now
            } else {
                _state = CHUNK_DATA;
            }
        }
        else if (_state == CHUNK_DATA)
        {
            if (_internalbuffer.size() < _currentChunkSize + 2) // +2 for \r\n
                break;
            _body += _internalbuffer.substr(0, _currentChunkSize);
            _internalbuffer.erase(0, _currentChunkSize + 2); // Consume data and \r\n
            if (_body.size() > MAX_BODY_SIZE) {
                _state = ERROR;
                _statusCode = 413;
            } else {
                _state = CHUNK_SIZE;
            }
        }
        else if (_state == BODY) 
        {
            if (_internalbuffer.size() < _contentLength) break;
            _body = _internalbuffer.substr(0, _contentLength);
            _internalbuffer.erase(0, _contentLength);
            _state = DONE;
        }
    }
}

void HttpRequest::reset()
{
    _internalbuffer.clear();
    _method.clear();
    _uri.clear();
    _httpversion.clear();
    _body.clear();
    _headers.clear();
    _contentLength = 0;
    _statusCode = 200;
    _state = REQUEST_LINE;
    _currentChunkSize = 0;
}

bool HttpRequest::feed(const std::string &data) 
{
    _internalbuffer += data;
    _parse();
    return (_state == DONE || _state == ERROR);
}
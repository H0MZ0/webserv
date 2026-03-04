#ifndef RESPONSE_HPP
#define RESPONSE_HPP

#include <string>
#include <map>
#include <sstream>

class Response {
private:
    int                                _statusCode;
    std::string                        _statusText;
    std::map<std::string, std::string> _headers;
    std::string                        _body;

public:
    Response();
    Response(int code, const std::string& body, const std::string& contentType);

    void        setStatus(int code, const std::string& text);
    void        setHeader(const std::string& key, const std::string& value);
    void        setBody(const std::string& body);
    void        addHeader(const std::string& key, const std::string& value);

    int         getStatusCode()  const;
    std::string getHeader(const std::string& key) const;
    std::string getBody()        const;

    std::string toString() const;  // Serializes to HTTP wire format
};

#endif
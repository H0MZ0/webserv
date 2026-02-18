#ifndef RESPONSE_HPP
#define RESPONSE_HPP


# include <iostream>
# include <string>
# include <map>

class Response {
private:
    int         _statusCode;
    std::string _body;
    std::string _contentType;
    std::map<std::string, std::string> _headers;

public:
    Response();
    Response(int code, const std::string& body, const std::string& contentType);

    void setHeader(const std::string& key, const std::string& val);
    std::string getHeader(const std::string& key) const;
    int         getStatusCode() const;
    std::string getBody() const;
    std::string getContentType() const;

    std::string build() const; // Builds full HTTP response string: "HTTP/1.1 200 OK\r\n..."
};


#endif